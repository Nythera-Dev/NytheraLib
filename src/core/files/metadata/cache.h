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
    void write(std::string key, std::string revision, Values values, std::uint64_t generation);
    void clear();
    [[nodiscard]] std::uint64_t generation() const { return m_generation.load(); }

  private:
    void enqueue(std::function<void(sqlite3*)> task);
    void run();

    std::filesystem::path m_path;
    std::int64_t m_byteLimit;
    std::mutex m_mutex;
    std::condition_variable m_ready;
    std::deque<std::function<void(sqlite3*)>> m_pending;
    bool m_stopping = false;
    std::atomic<std::uint64_t> m_generation = 0;
    std::thread m_thread;
  };
} // namespace nythera::metadata
