#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace nythera::files {

  enum class WorkPriority : std::uint8_t {
    Interactive = 0,
    Normal = 1,
    Prefetch = 2,
    Background = 3,
  };

  class WorkScheduler {
  private:
    struct Impl;

  public:
    using Token = std::uint64_t;

    struct Stats {
      std::size_t maxWorkers = 1;
      std::size_t spawnedThreads = 0;
      std::size_t activeWorkers = 0;
      std::size_t queuedItems = 0;
      std::size_t activeDrives = 0;
    };

    class Lease {
    public:
      Lease() = default;
      ~Lease();
      Lease(const Lease&) = delete;
      Lease& operator=(const Lease&) = delete;
      Lease(Lease&& other) noexcept;
      Lease& operator=(Lease&& other) noexcept;

      [[nodiscard]] bool active() const noexcept { return m_active; }
      [[nodiscard]] explicit operator bool() const noexcept { return m_active; }
      [[nodiscard]] bool holdsDrive(const std::string& drive) const noexcept;
      [[nodiscard]] bool tryAcquireDrive(const std::string& drive);
      void release() noexcept;

    private:
      friend class WorkScheduler;
      Lease(std::shared_ptr<Impl> impl, std::vector<std::string> drives) noexcept;

      std::shared_ptr<Impl> m_impl;
      std::vector<std::string> m_drives;
      bool m_active = false;
    };

    [[nodiscard]] static std::size_t
    defaultWorkerLimit(unsigned logicalCpus = std::thread::hardware_concurrency()) noexcept;

    explicit WorkScheduler(std::size_t maxWorkers = defaultWorkerLimit());
    ~WorkScheduler();
    WorkScheduler(const WorkScheduler&) = delete;
    WorkScheduler& operator=(const WorkScheduler&) = delete;

    [[nodiscard]] std::size_t maxWorkers() const noexcept;
    [[nodiscard]] Stats stats() const;

    Token submit(
        WorkPriority priority,
        std::vector<std::string> drives,
        std::function<void(Lease&)> work
    );

    Token acquireAsync(
        WorkPriority priority,
        std::vector<std::string> drives,
        std::function<void(Lease)> onGranted
    );

    [[nodiscard]] Lease acquireBlocking(
        WorkPriority priority,
        std::vector<std::string> drives,
        const std::function<bool()>& isCancelled = {}
    );

    void notifyWaiters();
    bool cancel(Token token);
    bool updatePriority(Token token, WorkPriority newPriority);
    void shutdown();

  private:
    std::shared_ptr<Impl> m_impl;
  };

} // namespace nythera::files
