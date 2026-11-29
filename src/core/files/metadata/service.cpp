#include "core/files/metadata/service.h"

#include "core/files/metadata/cache.h"
#include "core/files/metadata/extract.h"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <format>
#include <set>
#include <thread>
#include <unordered_map>
#include <utility>

namespace nythera::metadata {
  namespace {
    std::string cacheKey(const Request& request) {
      auto key = request.location;
      key += '\0';
      key += request.mime;
      for (const auto role : request.roles)
        key += std::format(":{}", static_cast<int>(role));
      return key;
    }
    std::string jobKey(const Request& request) {
      return cacheKey(request)
          + std::format(":{}:{}:{}", static_cast<int>(request.scope), request.persistent, request.revision);
    }
  } // namespace

  struct Service::State {
    using Callback = std::function<void(const Request&, Values)>;
    struct Job {
      Request request;
      std::map<Client, Priority> clients;
      std::shared_ptr<GCancellable> cancel{g_cancellable_new(), g_object_unref};
      std::optional<Source> source;
      bool running = false;
      Priority priority = Priority::Sort;
    };
    struct Reply {
      std::shared_ptr<Job> job;
      Values values;
    };
    using Queue = std::array<std::deque<std::shared_ptr<Job>>, 3>;
    static void enqueue(Queue& queue, const std::shared_ptr<Job>& job) {
      queue[static_cast<std::size_t>(job->priority)].push_back(job);
    }
    static std::shared_ptr<Job> take(Queue& queue) {
      for (auto& lane : queue) {
        if (!lane.empty()) {
          auto job = std::move(lane.front());
          lane.pop_front();
          return job;
        }
      }
      return {};
    }
    void rebuildQueues() {
      pending = {};
      blocked.clear();
      for (const auto& [key, job] : jobs) {
        if (!job->running)
          enqueue(job->source && drives.contains(job->source->drive) ? blocked[job->source->drive] : pending, job);
      }
      ready.notify_all();
    }
    explicit State(std::filesystem::path path) : cache(std::move(path)) {}
    ~State() {
      {
        const std::lock_guard lock(mutex);
        stopping = true;
        for (const auto& [key, job] : jobs)
          g_cancellable_cancel(job->cancel.get());
      }
      ready.notify_all();
      for (auto& thread : threads)
        thread.join();
    }
    void cancel(Client client, const std::set<std::string>& keep = {}) {
      for (auto it = jobs.begin(); it != jobs.end();) {
        if (!keep.contains(it->first))
          it->second->clients.erase(client);
        if (it->second->clients.empty()) {
          g_cancellable_cancel(it->second->cancel.get());
          it = jobs.erase(it);
        } else {
          it->second->priority = Priority::Sort;
          for (const auto& [id, priority] : it->second->clients)
            it->second->priority = std::min(it->second->priority, priority);
          ++it;
        }
      }
      std::erase_if(replies, [&](auto& item) {
        if (!keep.contains(item.first))
          item.second.job->clients.erase(client);
        return item.second.job->clients.empty();
      });
      rebuildQueues();
    }
    void run() {
      std::unique_lock lock(mutex);
      while (!stopping) {
        auto job = take(pending);
        if (!job) {
          ready.wait(lock);
          continue;
        }
        job->running = true;
        const auto cacheGeneration = cache.generation();
        if (!job->source) {
          lock.unlock();
          auto source = inspect(job->request, job->cancel.get());
          lock.lock();
          job->source.emplace(std::move(source));
        }
        const auto& drive = job->source->drive;
        if (!drive.empty() && !drives.insert(drive).second) {
          job->running = false;
          if (!job->clients.empty())
            enqueue(blocked[drive], job);
          continue;
        }
        lock.unlock();
        Values values;
        if (job->source->allowed && !g_cancellable_is_cancelled(job->cancel.get())) {
          const auto& revision = job->source->revision;
          const bool persistent = job->request.persistent && !revision.empty();
          const auto key = persistent ? cacheKey(job->request) : std::string{};
          auto cached = persistent ? cache.read(key, revision) : std::nullopt;
          values = cached ? std::move(*cached) : extract(job->request, job->cancel.get());
          if (!revision.empty() && inspect(job->request, job->cancel.get()).revision != revision)
            values.clear();
          else if (persistent && !cached && !g_cancellable_is_cancelled(job->cancel.get()))
            cache.write(key, revision, values, cacheGeneration);
        }
        lock.lock();
        if (!drive.empty()) {
          drives.erase(drive);
          if (auto waiting = blocked.find(drive); waiting != blocked.end()) {
            if (auto next = take(waiting->second))
              enqueue(pending, next);
            else
              blocked.erase(waiting);
          }
        }
        if (!job->clients.empty()) {
          auto key = jobKey(job->request);
          jobs.erase(key);
          replies.emplace(std::move(key), Reply{job, std::move(values)});
        }
        ready.notify_all();
      }
    }

    Cache cache;
    std::mutex mutex;
    std::condition_variable ready;
    bool stopping = false;
    Client nextClient = 0;
    std::unordered_map<Client, Callback> callbacks;
    std::unordered_map<std::string, std::shared_ptr<Job>> jobs;
    std::set<std::string> drives;
    Queue pending;
    std::unordered_map<std::string, Queue> blocked;
    std::unordered_map<std::string, Reply> replies;
    std::vector<std::thread> threads;
  };

  Service::Service(std::filesystem::path path) : m_state(std::make_unique<State>(std::move(path))) {}
  Service::~Service() = default;
  Service::Client Service::addClient() { return ++m_state->nextClient; }

  void Service::removeClient(Client client) {
    const std::lock_guard lock(m_state->mutex);
    m_state->cancel(client);
    m_state->callbacks.erase(client);
  }

  void
  Service::submit(Client client, std::vector<Request> requests, std::function<void(const Request&, Values)> callback) {
    const std::lock_guard lock(m_state->mutex);
    auto& state = *m_state;
    state.callbacks.insert_or_assign(client, std::move(callback));
    std::set<std::string> wanted;
    for (auto& request : requests) {
      std::ranges::sort(request.roles);
      request.roles.erase(std::unique(request.roles.begin(), request.roles.end()), request.roles.end());
      auto key = jobKey(request);
      if (!wanted.insert(key).second)
        continue;
      const auto finished = state.replies.find(key);
      if (finished != state.replies.end()) {
        finished->second.job->clients.insert_or_assign(client, request.priority);
        continue;
      }
      auto [it, inserted] = state.jobs.try_emplace(std::move(key));
      if (inserted) {
        it->second = std::make_shared<State::Job>();
        it->second->request = request;
      }
      it->second->clients.insert_or_assign(client, request.priority);
    }
    state.cancel(client, wanted);
    const auto maxWorkers = std::max(1U, std::thread::hardware_concurrency() / 2);
    const auto demand = std::min<std::size_t>(maxWorkers, state.jobs.size());
    while (state.threads.size() < demand) {
      try {
        state.threads.emplace_back([&state] { state.run(); });
      } catch (const std::system_error&) {
        break;
      }
    }
    state.ready.notify_all();
  }

  void Service::dispatch() {
    std::unordered_map<std::string, State::Reply> replies;
    {
      const std::lock_guard lock(m_state->mutex);
      replies.swap(m_state->replies);
    }
    for (auto& [key, reply] : replies)
      for (const auto& [client, priority] : reply.job->clients)
        if (auto found = m_state->callbacks.find(client); found != m_state->callbacks.end()) {
          auto callback = found->second;
          if (callback)
            callback(reply.job->request, reply.values);
        }
  }

  void Service::clearCache() { m_state->cache.clear(); }
} // namespace nythera::metadata
