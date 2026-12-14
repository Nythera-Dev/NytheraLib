#include "core/files/work_scheduler.h"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace nythera::files {
  namespace {

    std::vector<std::string> normalizeDrives(std::vector<std::string> drives) {
      std::erase_if(drives, [](const std::string& drive) { return drive.empty(); });
      std::ranges::sort(drives);
      drives.erase(std::ranges::unique(drives).begin(), drives.end());
      return drives;
    }

  } // namespace

  struct WorkScheduler::Impl {
    enum class ItemKind : std::uint8_t { Managed, Async, Blocking };

    struct BlockingWaiter {
      bool granted = false;
      Lease lease;
    };

    struct QueuedItem {
      Token token = 0;
      ItemKind kind = ItemKind::Managed;
      std::vector<std::string> drives;
      std::function<void(Lease&)> work;
      std::function<void(Lease)> onGranted;
      std::shared_ptr<BlockingWaiter> waiter;
    };

    struct ReadyManagedItem {
      std::vector<std::string> drives;
      std::function<void(Lease&)> work;
    };

    explicit Impl(std::size_t limit) : maxWorkers(std::max<std::size_t>(1, limit)) {}

    [[nodiscard]] bool drivesAvailableLocked(const std::vector<std::string>& drives) const {
      return std::ranges::none_of(drives, [this](const auto& drive) {
        return activeDrives.contains(drive);
      });
    }

    void reserveDrivesLocked(const std::vector<std::string>& drives) {
      for (const auto& drive : drives)
        activeDrives.insert(drive);
    }

    void releaseDrivesLocked(const std::vector<std::string>& drives) {
      for (const auto& drive : drives)
        activeDrives.erase(drive);
    }

    using CallbackList = std::vector<std::pair<std::function<void(Lease)>, Lease>>;

    static void dispatchLocked(const std::shared_ptr<Impl>& self, CallbackList& callbacks);

    static void workerLoop(const std::shared_ptr<Impl>& self);

    mutable std::mutex mutex;
    std::condition_variable cv;
    std::size_t maxWorkers = 1;
    bool stopping = false;
    Token nextToken = 1;
    std::size_t activeWorkers = 0;
    std::size_t idleThreads = 0;
    std::size_t startingThreads = 0;
    std::unordered_set<std::string> activeDrives;
    std::array<std::deque<QueuedItem>, 4> queues;
    std::deque<ReadyManagedItem> readyManaged;
    std::vector<std::thread> threads;
  };

  void
  WorkScheduler::Impl::dispatchLocked(const std::shared_ptr<Impl>& self, CallbackList& callbacks) {
    bool needNotify = false;
    while (!self->stopping && self->activeWorkers < self->maxWorkers) {
      bool found = false;
      for (auto& queue : self->queues) {
        for (auto it = queue.begin(); it != queue.end(); ++it) {
          if (!self->drivesAvailableLocked(it->drives))
            continue;
          auto item = std::move(*it);
          queue.erase(it);
          ++self->activeWorkers;
          self->reserveDrivesLocked(item.drives);
          if (item.kind == ItemKind::Managed) {
            self->readyManaged.push_back(
                ReadyManagedItem{std::move(item.drives), std::move(item.work)}
            );
            needNotify = true;
          } else if (item.kind == ItemKind::Async) {
            callbacks.emplace_back(std::move(item.onGranted), Lease(self, std::move(item.drives)));
          } else if (item.kind == ItemKind::Blocking && item.waiter) {
            item.waiter->lease = Lease(self, std::move(item.drives));
            item.waiter->granted = true;
            needNotify = true;
          }
          found = true;
          break;
        }
        if (found)
          break;
      }
      if (!found)
        break;
    }

    if (!self->readyManaged.empty() && !self->stopping) {
      while (self->idleThreads + self->startingThreads < self->readyManaged.size()
             && self->threads.size() < self->maxWorkers) {
        try {
          ++self->startingThreads;
          self->threads.emplace_back([self] { workerLoop(self); });
        } catch (const std::system_error&) {
          --self->startingThreads;
          break;
        }
      }
      needNotify = true;
    }

    if (needNotify)
      self->cv.notify_all();
  }

  void WorkScheduler::Impl::workerLoop(const std::shared_ptr<Impl>& self) {
    std::unique_lock lock(self->mutex);
    if (self->startingThreads > 0)
      --self->startingThreads;
    for (;;) {
      while (self->readyManaged.empty() && !self->stopping) {
        ++self->idleThreads;
        self->cv.wait(lock);
        --self->idleThreads;
      }
      if (self->stopping && self->readyManaged.empty())
        break;
      auto item = std::move(self->readyManaged.front());
      self->readyManaged.pop_front();
      Lease lease(self, std::move(item.drives));
      lock.unlock();
      if (item.work)
        item.work(lease);
      lease.release();
      lock.lock();
    }
  }

  WorkScheduler::Lease::Lease(std::shared_ptr<Impl> impl, std::vector<std::string> drives) noexcept
      : m_impl(std::move(impl)), m_drives(std::move(drives)), m_active(m_impl != nullptr) {}

  WorkScheduler::Lease::~Lease() { release(); }

  WorkScheduler::Lease::Lease(Lease&& other) noexcept
      : m_impl(std::move(other.m_impl)),
        m_drives(std::move(other.m_drives)),
        m_active(std::exchange(other.m_active, false)) {}

  WorkScheduler::Lease& WorkScheduler::Lease::operator=(Lease&& other) noexcept {
    if (this == &other)
      return *this;
    release();
    m_impl = std::move(other.m_impl);
    m_drives = std::move(other.m_drives);
    m_active = std::exchange(other.m_active, false);
    return *this;
  }

  bool WorkScheduler::Lease::holdsDrive(const std::string& drive) const noexcept {
    return m_active && std::ranges::contains(m_drives, drive);
  }

  bool WorkScheduler::Lease::tryAcquireDrive(const std::string& drive) {
    if (!m_active || !m_impl)
      return false;
    if (drive.empty() || holdsDrive(drive))
      return true;
    const std::scoped_lock lock(m_impl->mutex);
    if (m_impl->activeDrives.contains(drive))
      return false;
    m_impl->activeDrives.insert(drive);
    m_drives.push_back(drive);
    return true;
  }

  void WorkScheduler::Lease::release() noexcept {
    if (!m_active || !m_impl)
      return;
    const auto impl = std::move(m_impl);
    const auto drives = std::move(m_drives);
    m_active = false;

    Impl::CallbackList callbacks;
    {
      std::unique_lock lock(impl->mutex);
      impl->releaseDrivesLocked(drives);
      if (impl->activeWorkers > 0)
        --impl->activeWorkers;
      Impl::dispatchLocked(impl, callbacks);
    }
    for (auto& [callback, lease] : callbacks) {
      if (callback)
        callback(std::move(lease));
    }
  }

  std::size_t WorkScheduler::defaultWorkerLimit(unsigned logicalCpus) noexcept {
    return std::max<std::size_t>(1, static_cast<std::size_t>(logicalCpus) / 2);
  }

  WorkScheduler::WorkScheduler(std::size_t maxWorkers)
      : m_impl(std::make_shared<Impl>(maxWorkers)) {}

  WorkScheduler::~WorkScheduler() { shutdown(); }

  std::size_t WorkScheduler::maxWorkers() const noexcept { return m_impl->maxWorkers; }

  WorkScheduler::Stats WorkScheduler::stats() const {
    const std::scoped_lock lock(m_impl->mutex);
    std::size_t queued = 0;
    for (const auto& queue : m_impl->queues)
      queued += queue.size();
    return {
        .maxWorkers = m_impl->maxWorkers,
        .spawnedThreads = m_impl->threads.size(),
        .activeWorkers = m_impl->activeWorkers,
        .queuedItems = queued,
        .activeDrives = m_impl->activeDrives.size(),
    };
  }

  WorkScheduler::Token WorkScheduler::submit(
      WorkPriority priority,
      std::vector<std::string> drives,
      std::function<void(Lease&)> work
  ) {
    drives = normalizeDrives(std::move(drives));
    Impl::CallbackList callbacks;
    Token token = 0;
    {
      std::unique_lock lock(m_impl->mutex);
      if (m_impl->stopping)
        return 0;
      token = m_impl->nextToken++;
      m_impl->queues[static_cast<std::size_t>(priority)].push_back(
          Impl::QueuedItem{
              .token = token,
              .kind = Impl::ItemKind::Managed,
              .drives = std::move(drives),
              .work = std::move(work),
          }
      );
      Impl::dispatchLocked(m_impl, callbacks);
    }
    for (auto& [callback, lease] : callbacks) {
      if (callback)
        callback(std::move(lease));
    }
    return token;
  }

  WorkScheduler::Token WorkScheduler::acquireAsync(
      WorkPriority priority,
      std::vector<std::string> drives,
      std::function<void(Lease)> onGranted
  ) {
    drives = normalizeDrives(std::move(drives));
    Impl::CallbackList callbacks;
    Token token = 0;
    {
      std::unique_lock lock(m_impl->mutex);
      if (m_impl->stopping)
        return 0;
      token = m_impl->nextToken++;
      m_impl->queues[static_cast<std::size_t>(priority)].push_back(
          Impl::QueuedItem{
              .token = token,
              .kind = Impl::ItemKind::Async,
              .drives = std::move(drives),
              .onGranted = std::move(onGranted),
          }
      );
      Impl::dispatchLocked(m_impl, callbacks);
      if (!callbacks.empty())
        token = 0;
    }
    for (auto& [callback, lease] : callbacks) {
      if (callback)
        callback(std::move(lease));
    }
    return token;
  }

  WorkScheduler::Lease WorkScheduler::acquireBlocking(
      WorkPriority priority,
      std::vector<std::string> drives,
      const std::function<bool()>& isCancelled
  ) {
    drives = normalizeDrives(std::move(drives));
    auto waiter = std::make_shared<Impl::BlockingWaiter>();
    Impl::CallbackList callbacks;
    Lease granted;
    bool needRelease = false;
    {
      std::unique_lock lock(m_impl->mutex);
      if (m_impl->stopping || (isCancelled && isCancelled()))
        return {};
      const Token token = m_impl->nextToken++;
      m_impl->queues[static_cast<std::size_t>(priority)].push_back(
          Impl::QueuedItem{
              .token = token,
              .kind = Impl::ItemKind::Blocking,
              .drives = std::move(drives),
              .waiter = waiter,
          }
      );
      Impl::dispatchLocked(m_impl, callbacks);
      m_impl->cv.wait(lock, [&] {
        return waiter->granted || m_impl->stopping || (isCancelled && isCancelled());
      });
      if (waiter->granted) {
        granted = std::move(waiter->lease);
        if (m_impl->stopping || (isCancelled && isCancelled()))
          needRelease = true;
      } else {
        for (auto& queue : m_impl->queues) {
          const auto it = std::ranges::find(queue, token, &Impl::QueuedItem::token);
          if (it != queue.end()) {
            queue.erase(it);
            break;
          }
        }
      }
    }
    for (auto& [callback, lease] : callbacks) {
      if (callback)
        callback(std::move(lease));
    }
    if (needRelease) {
      granted.release();
      return {};
    }
    return granted;
  }

  void WorkScheduler::notifyWaiters() {
    const std::scoped_lock lock(m_impl->mutex);
    m_impl->cv.notify_all();
  }

  bool WorkScheduler::cancel(Token token) {
    if (token == 0)
      return false;
    Impl::QueuedItem removed;
    bool found = false;
    {
      const std::scoped_lock lock(m_impl->mutex);
      for (auto& queue : m_impl->queues) {
        const auto it = std::ranges::find(queue, token, &Impl::QueuedItem::token);
        if (it != queue.end()) {
          removed = std::move(*it);
          queue.erase(it);
          found = true;
          break;
        }
      }
    }
    return found;
  }

  bool WorkScheduler::updatePriority(Token token, WorkPriority newPriority) {
    if (token == 0)
      return false;
    Impl::CallbackList callbacks;
    bool moved = false;
    {
      std::unique_lock lock(m_impl->mutex);
      const auto targetIndex = static_cast<std::size_t>(newPriority);
      for (std::size_t i = 0; i < m_impl->queues.size(); ++i) {
        auto& queue = m_impl->queues[i];
        const auto it = std::ranges::find(queue, token, &Impl::QueuedItem::token);
        if (it == queue.end())
          continue;
        if (i != targetIndex) {
          auto item = std::move(*it);
          queue.erase(it);
          m_impl->queues[targetIndex].push_back(std::move(item));
          Impl::dispatchLocked(m_impl, callbacks);
        }
        moved = true;
        break;
      }
    }
    for (auto& [callback, lease] : callbacks) {
      if (callback)
        callback(std::move(lease));
    }
    return moved;
  }

  void WorkScheduler::shutdown() {
    std::array<std::deque<Impl::QueuedItem>, 4> droppedQueues;
    std::deque<Impl::ReadyManagedItem> droppedReady;
    std::vector<std::thread> threadsToJoin;
    {
      const std::scoped_lock lock(m_impl->mutex);
      m_impl->stopping = true;
      droppedQueues.swap(m_impl->queues);
      for (auto& ready : m_impl->readyManaged) {
        m_impl->releaseDrivesLocked(ready.drives);
        if (m_impl->activeWorkers > 0)
          --m_impl->activeWorkers;
      }
      droppedReady.swap(m_impl->readyManaged);
      threadsToJoin.swap(m_impl->threads);
      m_impl->cv.notify_all();
    }
    droppedQueues = {};
    droppedReady.clear();
    for (auto& thread : threadsToJoin) {
      if (thread.joinable())
        thread.join();
    }
  }

} // namespace nythera::files
