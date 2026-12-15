#include "core/files/metadata/service.h"

#include "core/files/metadata/cache.h"
#include "core/files/metadata/extract.h"
#include "core/files/work_scheduler.h"

#include <algorithm>
#include <condition_variable>
#include <format>
#include <mutex>
#include <optional>
#include <set>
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
          + std::format(
                 ":{}:{}:{}",
                 static_cast<int>(request.scope),
                 request.persistent,
                 request.revision
          );
    }

    files::WorkPriority toWorkPriority(Priority priority) noexcept {
      switch (priority) {
      case Priority::Visible:
        return files::WorkPriority::Interactive;
      case Priority::Prefetch:
        return files::WorkPriority::Prefetch;
      case Priority::Sort:
        return files::WorkPriority::Background;
      }
      return files::WorkPriority::Background;
    }
  } // namespace

  struct Service::State : std::enable_shared_from_this<Service::State> {
    using Callback = std::function<void(const Request&, Values)>;
    struct Job {
      Request request;
      std::map<Client, Priority> clients;
      std::shared_ptr<GCancellable> cancel{g_cancellable_new(), g_object_unref};
      std::optional<Source> source;
      bool running = false;
      bool queued = false;
      Priority priority = Priority::Sort;
      files::WorkScheduler::Token token = 0;
    };
    struct Reply {
      std::shared_ptr<Job> job;
      Values values;
    };

    State(
        std::filesystem::path path,
        std::shared_ptr<files::WorkScheduler> workScheduler,
        Extractors selected
    )
        : cache(std::move(path)),
          scheduler(
              workScheduler ? std::move(workScheduler) : std::make_shared<files::WorkScheduler>()
          ),
          extractors(std::move(selected)) {
      // A reduced selection must neither serve nor overwrite richer cached values.
      for (const Extractor& decoder : extractors) {
        cachePrefix += decoder.id;
        cachePrefix += ':';
      }
      cachePrefix += '\0';
    }

    void stopAndDrain() {
      std::vector<files::WorkScheduler::Token> tokensToCancel;
      {
        const std::scoped_lock lock(mutex);
        stopping = true;
        for (const auto& [key, job] : jobs) {
          g_cancellable_cancel(job->cancel.get());
          if (job->token != 0)
            tokensToCancel.push_back(std::exchange(job->token, 0));
          job->queued = false;
        }
      }
      for (const auto token : tokensToCancel)
        scheduler->cancel(token);
      std::unique_lock lock(mutex);
      drained.wait(lock, [this] { return runningCount == 0; });
    }

    void cancelLocked(
        Client client,
        const std::set<std::string>& keep,
        std::vector<files::WorkScheduler::Token>& tokensToCancel,
        std::vector<std::pair<std::shared_ptr<Job>, Priority>>& reprioritize
    ) {
      for (auto it = jobs.begin(); it != jobs.end();) {
        if (!keep.contains(it->first))
          it->second->clients.erase(client);
        if (it->second->clients.empty()) {
          g_cancellable_cancel(it->second->cancel.get());
          if (it->second->token != 0)
            tokensToCancel.push_back(std::exchange(it->second->token, 0));
          it->second->queued = false;
          it = jobs.erase(it);
        } else {
          const auto oldPriority = it->second->priority;
          it->second->priority = Priority::Sort;
          for (const auto& [id, priority] : it->second->clients)
            it->second->priority = std::min(it->second->priority, priority);
          if (it->second->priority != oldPriority && it->second->token != 0)
            reprioritize.emplace_back(it->second, it->second->priority);
          ++it;
        }
      }
      std::erase_if(replies, [&](auto& item) {
        if (!keep.contains(item.first))
          item.second.job->clients.erase(client);
        return item.second.job->clients.empty();
      });
    }

    static void scheduleJob(const std::shared_ptr<State>& self, const std::shared_ptr<Job>& job) {
      Priority priority = Priority::Sort;
      std::vector<std::string> drives;
      {
        const std::scoped_lock lock(self->mutex);
        if (self->stopping
            || job->clients.empty()
            || job->running
            || job->queued
            || g_cancellable_is_cancelled(job->cancel.get()))
          return;
        job->queued = true;
        priority = job->priority;
        if (job->source && !job->source->drive.empty())
          drives.push_back(job->source->drive);
      }

      const auto token = self->scheduler->submit(
          toWorkPriority(priority),
          std::move(drives),
          [self, job](files::WorkScheduler::Lease& lease) { runJob(self, job, lease); }
      );
      if (token == 0) {
        const std::scoped_lock lock(self->mutex);
        job->queued = false;
        return;
      }

      bool cancelToken = false;
      {
        const std::scoped_lock lock(self->mutex);
        if (self->stopping
            || job->clients.empty()
            || g_cancellable_is_cancelled(job->cancel.get())) {
          job->queued = false;
          cancelToken = true;
        } else if (job->queued) {
          job->token = token;
        }
      }
      if (cancelToken)
        self->scheduler->cancel(token);
    }

    static void runJob(
        const std::shared_ptr<State>& self,
        const std::shared_ptr<Job>& job,
        files::WorkScheduler::Lease& lease
    ) {
      std::size_t cacheGeneration = 0;
      {
        const std::scoped_lock lock(self->mutex);
        job->queued = false;
        job->token = 0;
        if (self->stopping || job->clients.empty() || g_cancellable_is_cancelled(job->cancel.get()))
          return;
        job->running = true;
        ++self->runningCount;
        cacheGeneration = self->cache.generation();
      }

      bool requeue = false;
      struct RunningGuard {
        std::shared_ptr<State> state;
        std::shared_ptr<Job> job;
        bool completed = false;
        ~RunningGuard() {
          const std::scoped_lock lock(state->mutex);
          job->running = false;
          if ((!completed) && (--state->runningCount == 0))
            state->drained.notify_all();
        }
      } guard{self, job};

      if (!job->source) {
        auto source = inspect(job->request, job->cancel.get());
        const std::scoped_lock lock(self->mutex);
        job->source.emplace(std::move(source));
      }

      std::string drive;
      bool allowed = false;
      std::string revision;
      {
        const std::scoped_lock lock(self->mutex);
        if (self->stopping || job->clients.empty() || g_cancellable_is_cancelled(job->cancel.get()))
          return;
        drive = job->source->drive;
        allowed = job->source->allowed;
        revision = job->source->revision;
      }

      if (!drive.empty() && !lease.holdsDrive(drive) && !lease.tryAcquireDrive(drive)) {
        requeue = true;
      } else {
        Values values;
        if (allowed && !g_cancellable_is_cancelled(job->cancel.get())) {
          const bool persistent = job->request.persistent && !revision.empty();
          const auto key = persistent ? self->cachePrefix + cacheKey(job->request) : std::string{};
          auto cached = persistent ? self->cache.read(key, revision) : std::nullopt;
          values = cached ? std::move(*cached)
                          : extract(job->request, job->cancel.get(), self->extractors);
          if (!revision.empty() && inspect(job->request, job->cancel.get()).revision != revision)
            values.clear();
          else if (persistent && !cached && !g_cancellable_is_cancelled(job->cancel.get()))
            self->cache.write(key, revision, values, cacheGeneration);
        }

        const std::scoped_lock lock(self->mutex);
        job->running = false;
        if (!job->clients.empty()
            && !self->stopping
            && !g_cancellable_is_cancelled(job->cancel.get())) {
          auto key = jobKey(job->request);
          self->jobs.erase(key);
          self->replies.emplace(std::move(key), Reply{job, std::move(values)});
        }
        guard.completed = true;
        if (--self->runningCount == 0)
          self->drained.notify_all();
        return;
      }

      if (requeue) {
        {
          const std::scoped_lock lock(self->mutex);
          job->running = false;
          guard.completed = true;
          if (--self->runningCount == 0)
            self->drained.notify_all();
        }
        scheduleJob(self, job);
      }
    }

    Cache cache;
    std::shared_ptr<files::WorkScheduler> scheduler;
    const Extractors extractors;
    std::string cachePrefix;
    std::mutex mutex;
    std::condition_variable drained;
    std::size_t runningCount = 0;
    bool stopping = false;
    Client nextClient = 0;
    std::unordered_map<Client, Callback> callbacks;
    std::unordered_map<std::string, std::shared_ptr<Job>> jobs;
    std::unordered_map<std::string, Reply> replies;
  };

  Service::Service(
      std::filesystem::path path,
      std::shared_ptr<files::WorkScheduler> scheduler,
      Extractors extractors
  )
      : m_state(
            std::make_shared<State>(std::move(path), std::move(scheduler), std::move(extractors))
        ) {}

  Service::~Service() {
    if (m_state)
      m_state->stopAndDrain();
  }

  Service::Client Service::addClient() {
    const std::scoped_lock lock(m_state->mutex);
    return ++m_state->nextClient;
  }

  void Service::removeClient(Client client) {
    std::vector<files::WorkScheduler::Token> tokensToCancel;
    std::vector<std::pair<std::shared_ptr<State::Job>, Priority>> reprioritize;
    {
      const std::scoped_lock lock(m_state->mutex);
      m_state->cancelLocked(client, {}, tokensToCancel, reprioritize);
      m_state->callbacks.erase(client);
    }
    for (const auto token : tokensToCancel)
      m_state->scheduler->cancel(token);
    for (const auto& [job, priority] : reprioritize) {
      files::WorkScheduler::Token token = 0;
      {
        const std::scoped_lock lock(m_state->mutex);
        token = job->token;
      }
      if (token != 0)
        m_state->scheduler->updatePriority(token, toWorkPriority(priority));
    }
  }

  void Service::submit(
      Client client,
      std::vector<Request> requests,
      std::function<void(const Request&, Values)> callback
  ) {
    std::vector<std::shared_ptr<State::Job>> toSchedule;
    std::vector<files::WorkScheduler::Token> tokensToCancel;
    std::vector<std::pair<std::shared_ptr<State::Job>, Priority>> reprioritize;
    {
      const std::scoped_lock lock(m_state->mutex);
      auto& state = *m_state;
      state.callbacks.insert_or_assign(client, std::move(callback));
      std::set<std::string> wanted;
      for (auto& request : requests) {
        std::ranges::sort(request.roles);
        request.roles.erase(std::ranges::unique(request.roles).begin(), request.roles.end());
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
          toSchedule.push_back(it->second);
        } else if (!it->second->running && !it->second->queued) {
          toSchedule.push_back(it->second);
        }
        it->second->clients.insert_or_assign(client, request.priority);
      }
      state.cancelLocked(client, wanted, tokensToCancel, reprioritize);
    }
    for (const auto token : tokensToCancel)
      m_state->scheduler->cancel(token);
    for (const auto& [job, priority] : reprioritize) {
      files::WorkScheduler::Token token = 0;
      {
        const std::scoped_lock lock(m_state->mutex);
        token = job->token;
      }
      if (token != 0)
        m_state->scheduler->updatePriority(token, toWorkPriority(priority));
    }
    for (const auto& job : toSchedule)
      State::scheduleJob(m_state, job);
  }

  void Service::dispatch() {
    std::unordered_map<std::string, State::Reply> replies;
    std::unordered_map<Client, State::Callback> callbacks;
    {
      const std::scoped_lock lock(m_state->mutex);
      replies.swap(m_state->replies);
      callbacks = m_state->callbacks;
    }
    for (auto& [key, reply] : replies)
      for (const auto& [client, priority] : reply.job->clients)
        if (auto found = callbacks.find(client); found != callbacks.end() && found->second)
          found->second(reply.job->request, reply.values);
  }

  void Service::clearCache() { m_state->cache.requestInfo(true, {}); }

  void Service::setCacheBudget(std::int64_t bytes) { m_state->cache.setBudget(bytes); }

  void Service::requestCacheInfo(bool clear, std::function<void(CacheInfo)> callback) {
    m_state->cache.requestInfo(clear, std::move(callback));
  }
} // namespace nythera::metadata
