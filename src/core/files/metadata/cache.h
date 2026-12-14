#pragma once

#include "core/files/metadata/service.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

struct sqlite3;

namespace nythera::metadata {
  class Cache {
  public:
    static constexpr std::int64_t defaultByteLimit = 100 * 1024 * 1024;
    explicit Cache(std::filesystem::path path, std::int64_t byteLimit = defaultByteLimit);
    ~Cache();
    std::optional<Values> read(const std::string& key, const std::string& revision);
    void
    write(std::string key, std::string revision, const Values& values, std::uint64_t generation);
    void setBudget(std::int64_t bytes);
    void requestInfo(bool clear, std::function<void(Service::CacheInfo)> callback);
    [[nodiscard]] std::uint64_t generation() const { return m_generation.load(); }

  private:
    enum class TaskKind { Data, Maintain, Inspect };
    struct Task {
      std::function<void(sqlite3*)> run;
      TaskKind kind;
    };
    void enqueue(std::function<void(sqlite3*)> task, TaskKind kind = TaskKind::Data);
    void run();

    std::filesystem::path m_path;
    std::atomic<std::int64_t> m_byteLimit;
    std::mutex m_mutex;
    std::condition_variable m_ready;
    std::deque<Task> m_pending;
    bool m_stopping = false;
    std::atomic<std::uint64_t> m_generation = 0;
    std::thread m_thread;
  };
} // namespace nythera::metadata
