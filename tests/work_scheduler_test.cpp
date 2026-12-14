#include "core/files/storage_identity.h"
#include "core/files/work_scheduler.h"
#include "test_isolation.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <sys/sysmacros.h>
#include <thread>
#include <vector>

namespace {
  using namespace nythera::files;
  using namespace std::chrono_literals;
  namespace fs = std::filesystem;

  void writeText(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    TEST_CHECK(out << text);
  }

  void testWorkerLimits() {
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(0) == 1);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(1) == 1);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(2) == 1);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(3) == 1);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(4) == 2);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(16) == 8);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(64) == 32);
    TEST_CHECK(WorkScheduler::defaultWorkerLimit(128) == 64);
  }

  void testDemandDrivenSpawningAndConcurrency() {
    WorkScheduler scheduler(4);
    TEST_CHECK(scheduler.maxWorkers() == 4);
    TEST_CHECK(scheduler.stats().spawnedThreads == 0);

    std::atomic_int done = 0;
    std::mutex mutex;
    std::condition_variable cv;
    scheduler.submit(WorkPriority::Normal, {}, [&](WorkScheduler::Lease&) {
      done.fetch_add(1);
      cv.notify_all();
    });
    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return done.load() == 1; }));
    }
    TEST_CHECK(scheduler.stats().spawnedThreads == 1);

    std::atomic_int active = 0;
    std::atomic_int peak = 0;
    std::atomic_int started = 0;
    bool release = false;
    for (int i = 0; i < 6; ++i) {
      scheduler.submit(WorkPriority::Normal, {}, [&](WorkScheduler::Lease&) {
        const int now = active.fetch_add(1) + 1;
        int expected = peak.load();
        while (expected < now && !peak.compare_exchange_weak(expected, now)) {
        }
        started.fetch_add(1);
        cv.notify_all();
        {
          std::unique_lock lock(mutex);
          cv.wait(lock, [&] { return release; });
        }
        active.fetch_sub(1);
        done.fetch_add(1);
        cv.notify_all();
      });
    }

    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return started.load() == 4; }));
      std::this_thread::sleep_for(15ms);
      TEST_CHECK(started.load() == 4);
      TEST_CHECK(peak.load() == 4);
      TEST_CHECK(scheduler.stats().spawnedThreads == 4);
      release = true;
    }
    cv.notify_all();
    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return done.load() == 7; }));
    }
  }

  void testHddSerializationAndMultiDriveContention() {
    WorkScheduler scheduler(4);
    std::mutex mutex;
    std::condition_variable cv;
    bool releaseFirst = false;
    std::atomic_int hddAActive = 0;
    std::atomic_int hddAPeak = 0;
    std::atomic_bool firstEntered = false;
    std::atomic_bool ssdFinished = false;
    std::atomic_int blockedStarted = 0;
    std::atomic_int totalDone = 0;

    // Hold hdd-a and hdd-b together.
    scheduler.submit(WorkPriority::Interactive, {"hdd-a", "hdd-b"}, [&](WorkScheduler::Lease&) {
      const int cur = hddAActive.fetch_add(1) + 1;
      int expected = hddAPeak.load();
      while (expected < cur && !hddAPeak.compare_exchange_weak(expected, cur)) {
      }
      firstEntered.store(true);
      cv.notify_all();
      {
        std::unique_lock lock(mutex);
        cv.wait(lock, [&] { return releaseFirst; });
      }
      hddAActive.fetch_sub(1);
      totalDone.fetch_add(1);
      cv.notify_all();
    });

    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return firstEntered.load(); }));
    }

    // Both hdd-a-only and hdd-b-only must wait; SSD (empty drive) must run immediately.
    scheduler.submit(WorkPriority::Interactive, {"hdd-a"}, [&](WorkScheduler::Lease&) {
      const int cur = hddAActive.fetch_add(1) + 1;
      int expected = hddAPeak.load();
      while (expected < cur && !hddAPeak.compare_exchange_weak(expected, cur)) {
      }
      blockedStarted.fetch_add(1);
      hddAActive.fetch_sub(1);
      totalDone.fetch_add(1);
      cv.notify_all();
    });
    scheduler.submit(WorkPriority::Interactive, {"hdd-b"}, [&](WorkScheduler::Lease&) {
      blockedStarted.fetch_add(1);
      totalDone.fetch_add(1);
      cv.notify_all();
    });
    scheduler.submit(WorkPriority::Interactive, {}, [&](WorkScheduler::Lease&) {
      ssdFinished.store(true);
      totalDone.fetch_add(1);
      cv.notify_all();
    });

    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return ssdFinished.load(); }));
      std::this_thread::sleep_for(15ms);
      TEST_CHECK(blockedStarted.load() == 0);
      releaseFirst = true;
    }
    cv.notify_all();

    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return totalDone.load() == 4; }));
    }
    TEST_CHECK(hddAPeak.load() == 1);
  }

  void testPriorityOrderingAndSharedPool() {
    WorkScheduler scheduler(1);
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::string> order;
    auto blocker = scheduler.acquireBlocking(WorkPriority::Normal, {});
    TEST_CHECK(blocker.active());

    auto promotedToken = scheduler.submit(WorkPriority::Background, {}, [&](WorkScheduler::Lease&) {
      std::scoped_lock lock(mutex);
      order.emplace_back("promoted-interactive");
      cv.notify_all();
    });
    scheduler.submit(WorkPriority::Prefetch, {}, [&](WorkScheduler::Lease&) {
      std::scoped_lock lock(mutex);
      order.emplace_back("prefetch");
      cv.notify_all();
    });
    auto cancelledToken =
        scheduler.submit(WorkPriority::Interactive, {}, [&](WorkScheduler::Lease&) {
          std::scoped_lock lock(mutex);
          order.emplace_back("cancelled");
          cv.notify_all();
        });
    scheduler.acquireAsync(WorkPriority::Interactive, {}, [&](WorkScheduler::Lease lease) {
      {
        std::scoped_lock lock(mutex);
        order.emplace_back("async-interactive");
      }
      lease.release();
      cv.notify_all();
    });

    TEST_CHECK(scheduler.cancel(cancelledToken));
    TEST_CHECK(scheduler.updatePriority(promotedToken, WorkPriority::Interactive));

    blocker.release();

    {
      std::unique_lock lock(mutex);
      TEST_CHECK(cv.wait_for(lock, 2s, [&] { return order.size() == 3; }));
    }
    TEST_CHECK(order[0] == "async-interactive");
    TEST_CHECK(order[1] == "promoted-interactive");
    TEST_CHECK(order[2] == "prefetch");
  }

  void testBlockingCancelWakeup() {
    WorkScheduler scheduler(1);
    std::atomic_bool cancelled = false;
    std::atomic_bool returned = false;
    auto blocker = scheduler.acquireBlocking(WorkPriority::Interactive, {});
    TEST_CHECK(blocker.active());

    std::thread waiter([&] {
      auto lease = scheduler.acquireBlocking(WorkPriority::Interactive, {}, [&] {
        return cancelled.load();
      });
      TEST_CHECK(!lease.active());
      returned.store(true);
    });

    std::this_thread::sleep_for(20ms);
    TEST_CHECK(!returned.load());
    cancelled.store(true);
    scheduler.notifyWaiters();
    waiter.join();
    TEST_CHECK(returned.load());
  }

  void testStorageIdentity(const fs::path& root) {
    const auto sysfs = root / "sys";
    // Physical rotational HDD: /sys/devices/pci0/ata1/block/sda
    const auto sda = sysfs / "devices" / "pci0" / "ata1" / "block" / "sda";
    writeText(sda / "queue" / "rotational", "1\n");
    writeText(sda / "sda1" / "partition", "1\n");
    fs::create_directories(sysfs / "dev" / "block");
    fs::create_symlink(sda / "sda1", sysfs / "dev" / "block" / "8:1");

    // Physical SSD: /sys/devices/pci0/nvme0/nvme0n1
    const auto nvme = sysfs / "devices" / "pci0" / "nvme0" / "nvme0n1";
    writeText(nvme / "queue" / "rotational", "0\n");
    fs::create_symlink(nvme, sysfs / "dev" / "block" / "259:0");

    // Single-slave dm device backed by sda1
    const auto dm0 = sysfs / "devices" / "virtual" / "block" / "dm-0";
    fs::create_directories(dm0 / "slaves");
    fs::create_symlink(sda / "sda1", dm0 / "slaves" / "sda1");
    fs::create_symlink(dm0, sysfs / "dev" / "block" / "253:0");

    // Multi-slave dm device backed by sda1 + nvme0n1
    const auto dm1 = sysfs / "devices" / "virtual" / "block" / "dm-1";
    fs::create_directories(dm1 / "slaves");
    fs::create_symlink(sda / "sda1", dm1 / "slaves" / "sda1");
    fs::create_symlink(nvme, dm1 / "slaves" / "nvme0n1");
    fs::create_symlink(dm1, sysfs / "dev" / "block" / "253:1");

    // Virtual loop device with rotational=1 must be ignored
    const auto loop0 = sysfs / "devices" / "virtual" / "block" / "loop0";
    writeText(loop0 / "queue" / "rotational", "1\n");
    fs::create_symlink(loop0, sysfs / "dev" / "block" / "7:0");

    const auto hddKey = identifyStorageForDevice(makedev(8, 1), sysfs);
    TEST_CHECK(hddKey.isPhysicalHdd());
    TEST_CHECK(hddKey.hddId == fs::canonical(sda).string());

    TEST_CHECK(!identifyStorageForDevice(makedev(259, 0), sysfs).isPhysicalHdd());
    TEST_CHECK(identifyStorageForDevice(makedev(253, 0), sysfs) == hddKey);
    TEST_CHECK(!identifyStorageForDevice(makedev(253, 1), sysfs).isPhysicalHdd());
    TEST_CHECK(!identifyStorageForDevice(makedev(7, 0), sysfs).isPhysicalHdd());

    TEST_CHECK(isRemoteFilesystemType("nfs"));
    TEST_CHECK(isRemoteFilesystemType("nfs4"));
    TEST_CHECK(isRemoteFilesystemType("cifs"));
    TEST_CHECK(isRemoteFilesystemType("smb3"));
    TEST_CHECK(isRemoteFilesystemType("fuse.sshfs"));
    TEST_CHECK(!isRemoteFilesystemType("ext4"));
    TEST_CHECK(!isRemoteFilesystemType("btrfs"));

    TEST_CHECK(!identifyStorageForPath("smb://server/share/file.txt", sysfs).isPhysicalHdd());
    TEST_CHECK(!identifyStorageForPath("sftp://host/path", sysfs).isPhysicalHdd());
  }
} // namespace

int main() {
  return nythera::test::runTest([] {
    nythera::test::ScopedTestEnv env({.prefix = "nythera-work-scheduler"});
    testWorkerLimits();
    testDemandDrivenSpawningAndConcurrency();
    testHddSerializationAndMultiDriveContention();
    testPriorityOrderingAndSharedPool();
    testBlockingCancelWakeup();
    testStorageIdentity(env.work());
  });
}
