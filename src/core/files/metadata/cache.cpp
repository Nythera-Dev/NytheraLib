#include "core/files/metadata/cache.h"

#include <algorithm>
#include <future>
#include <nlohmann/json.hpp>
#include <sqlite3.h>

namespace nythera::metadata {
  namespace {
    using Json = nlohmann::json;
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

    bool execute(sqlite3* db, const char* sql) {
      return db && sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    }
    Statement prepare(sqlite3* db, const char* sql) {
      sqlite3_stmt* result = nullptr;
      if (db)
        sqlite3_prepare_v2(db, sql, -1, &result, nullptr);
      return {result, sqlite3_finalize};
    }
    void bind(sqlite3_stmt* stmt, int column, const std::string& value) {
      sqlite3_bind_blob(
          stmt,
          column,
          value.data(),
          static_cast<int>(value.size()),
          SQLITE_TRANSIENT
      );
    }
    std::string encode(const Values& values) {
      auto data = Json::array();
      for (const auto& [role, value] : values)
        std::visit(
            [&](const auto& item) {
              data.push_back({static_cast<int>(role), value.index(), item});
            },
            value
        );
      return data.dump();
    }
    std::optional<Values> decode(sqlite3_stmt* row) {
      const auto* raw = static_cast<const char*>(sqlite3_column_blob(row, 0));
      if (!raw)
        return std::nullopt;
      try {
        Values values;
        for (const auto& item : Json::parse(raw, raw + sqlite3_column_bytes(row, 0))) {
          const auto role = static_cast<Role>(item.at(0).get<int>());
          switch (item.at(1).get<unsigned>()) {
          case 0:
            values.emplace(role, item.at(2).get<std::string>());
            break;
          case 1:
            values.emplace(role, item.at(2).get<std::int64_t>());
            break;
          case 2:
            values.emplace(role, item.at(2).get<double>());
            break;
          case 3:
            values.emplace(role, item.at(2).get<Dimensions>());
            break;
          default:
            return std::nullopt;
          }
        }
        return values;
      } catch (const Json::exception&) {
        return std::nullopt;
      }
    }
    std::int64_t scalar(sqlite3* db, const char* sql) {
      auto stmt = prepare(db, sql);
      return stmt && sqlite3_step(stmt.get()) == SQLITE_ROW ? sqlite3_column_int64(stmt.get(), 0)
                                                            : 0;
    }
    void prune(sqlite3* db, std::int64_t limit) {
      execute(db, "DELETE FROM metadata WHERE seen < unixepoch('now')*1000-7776000000");
      const auto pageSize = scalar(db, "PRAGMA page_size");
      const auto usedPages = [&] {
        return scalar(db, "PRAGMA page_count") - scalar(db, "PRAGMA freelist_count");
      };
      for (auto pages = usedPages(); pages * pageSize > limit; pages = usedPages()) {
        // Delete the least recently used rows, estimating a bounded batch from the page overage.
        const auto rows = scalar(db, "SELECT count(*) FROM metadata");
        if (rows == 0)
          break;
        const auto excess = pages - limit / pageSize;
        const auto batch = std::clamp(excess * rows / pages, std::int64_t{1}, std::int64_t{128});
        auto stmt = prepare(
            db,
            "DELETE FROM metadata WHERE rowid IN "
            "(SELECT rowid FROM metadata ORDER BY seen, rowid LIMIT ?1)"
        );
        if (!stmt)
          break;
        sqlite3_bind_int64(stmt.get(), 1, batch);
        if (sqlite3_step(stmt.get()) != SQLITE_DONE || sqlite3_changes(db) == 0)
          break;
      }
    }
  } // namespace

  Cache::Cache(std::filesystem::path path, std::int64_t byteLimit)
      : m_path(std::move(path)), m_byteLimit(byteLimit) {}
  Cache::~Cache() {
    {
      const std::scoped_lock lock(m_mutex);
      m_stopping = true;
    }
    m_ready.notify_one();
    if (m_thread.joinable())
      m_thread.join();
  }

  void Cache::enqueue(std::function<void(sqlite3*)> task, TaskKind kind) {
    {
      const std::scoped_lock lock(m_mutex);
      m_pending.push_back({std::move(task), kind});
      if (!m_thread.joinable())
        m_thread = std::thread([this] { run(); });
    }
    m_ready.notify_one();
  }

  void Cache::run() {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(nullptr, sqlite3_close);
    const auto openDatabase = [&](bool create) {
      if (db || m_path.empty())
        return;
      if (create) {
        std::error_code error;
        std::filesystem::create_directories(m_path.parent_path(), error);
        if (error)
          return;
      }
      sqlite3* opened = nullptr;
      if (sqlite3_open_v2(
              m_path.c_str(),
              &opened,
              SQLITE_OPEN_READWRITE | (create ? SQLITE_OPEN_CREATE : 0),
              nullptr
          )
          != SQLITE_OK) {
        sqlite3_close(opened);
        return;
      }
      db.reset(opened);
      sqlite3_busy_timeout(db.get(), 1500);
      execute(
          db.get(),
          "PRAGMA auto_vacuum=INCREMENTAL; PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;"
          "CREATE TABLE IF NOT EXISTS metadata (key BLOB PRIMARY KEY, revision BLOB NOT NULL,"
          "value BLOB NOT NULL, seen INTEGER NOT NULL)"
      );
      prune(db.get(), m_byteLimit);
    };
    auto maintenance = std::chrono::steady_clock::now();
    for (;;) {
      std::deque<Task> batch;
      {
        std::unique_lock lock(m_mutex);
        m_ready.wait(lock, [&] { return m_stopping || !m_pending.empty(); });
        if (m_pending.empty())
          return;
        batch.swap(m_pending);
      }
      bool transaction = false;
      for (auto& task : batch) {
        if (task.kind != TaskKind::Inspect)
          openDatabase(task.kind == TaskKind::Data);
        if (task.kind != TaskKind::Data && transaction) {
          execute(db.get(), "COMMIT");
          transaction = false;
        } else if (task.kind == TaskKind::Data && db && !transaction) {
          execute(db.get(), "BEGIN IMMEDIATE");
          transaction = true;
        }
        task.run(db.get());
      }
      const bool overLimit =
          scalar(db.get(), "PRAGMA page_count") * scalar(db.get(), "PRAGMA page_size")
          > m_byteLimit;
      const bool maintain =
          overLimit || std::chrono::steady_clock::now() - maintenance >= std::chrono::seconds(15);
      if (maintain) {
        prune(db.get(), m_byteLimit);
        maintenance = std::chrono::steady_clock::now();
      }
      if (transaction)
        execute(db.get(), "COMMIT");
      if (maintain)
        execute(db.get(), "PRAGMA incremental_vacuum; PRAGMA wal_checkpoint(TRUNCATE)");
    }
  }

  std::optional<Values> Cache::read(const std::string& key, const std::string& revision) {
    auto reply = std::make_shared<std::promise<std::optional<Values>>>();
    auto result = reply->get_future();
    enqueue([reply, key, revision](sqlite3* db) {
      auto stmt = prepare(
          db,
          "SELECT value FROM metadata WHERE key=?1 AND revision=?2 AND "
          "seen>=unixepoch('now')*1000-7776000000"
      );
      if (!stmt) {
        reply->set_value(std::nullopt);
        return;
      }
      bind(stmt.get(), 1, key);
      bind(stmt.get(), 2, revision);
      auto value = sqlite3_step(stmt.get()) == SQLITE_ROW ? decode(stmt.get()) : std::nullopt;
      stmt.reset();
      if (value) {
        auto touch = prepare(
            db,
            "UPDATE metadata SET seen=(unixepoch('now')*1000+CAST(substr(strftime('%f','now'),4) "
            "AS INTEGER)) WHERE "
            "key=?1 AND revision=?2"
        );
        if (touch) {
          bind(touch.get(), 1, key);
          bind(touch.get(), 2, revision);
          sqlite3_step(touch.get());
        }
      }
      reply->set_value(std::move(value));
    });
    return result.get();
  }

  void Cache::write(
      std::string key,
      std::string revision,
      const Values& values,
      std::uint64_t generation
  ) {
    enqueue([this,
             key = std::move(key),
             revision = std::move(revision),
             value = encode(values),
             generation](sqlite3* db) {
      if (generation != m_generation)
        return;
      auto stmt = prepare(
          db,
          "INSERT OR REPLACE INTO metadata "
          "VALUES(?1,?2,?3,(unixepoch('now')*1000+CAST(substr(strftime('%f','now'),4) "
          "AS INTEGER)))"
      );
      if (stmt) {
        bind(stmt.get(), 1, key);
        bind(stmt.get(), 2, revision);
        bind(stmt.get(), 3, value);
        sqlite3_step(stmt.get());
      }
    });
  }

  void Cache::setBudget(std::int64_t bytes) {
    if (m_byteLimit.exchange(bytes) == bytes)
      return;
    enqueue(
        [this](sqlite3* db) {
          prune(db, m_byteLimit);
          execute(db, "PRAGMA incremental_vacuum; PRAGMA wal_checkpoint(TRUNCATE)");
        },
        TaskKind::Maintain
    );
  }

  void Cache::requestInfo(bool clear, std::function<void(Service::CacheInfo)> callback) {
    if (clear)
      ++m_generation;
    enqueue(
        [this, clear, callback = std::move(callback)](sqlite3* db) {
          Service::CacheInfo info{.complete = !m_path.empty()};
          if (m_path.empty()) {
            if (callback)
              callback(info);
            return;
          }
          if (clear && db) {
            info.complete = execute(db, "DELETE FROM metadata");
            info.complete = execute(db, "PRAGMA incremental_vacuum") && info.complete;
            int logPages = 0;
            int checkpointedPages = 0;
            info.complete = db
                && sqlite3_wal_checkpoint_v2(
                       db,
                       nullptr,
                       SQLITE_CHECKPOINT_TRUNCATE,
                       &logPages,
                       &checkpointedPages
                   ) == SQLITE_OK
                && info.complete;
          }
          for (const auto* suffix : {"", "-wal", "-shm", "-journal"}) {
            std::error_code error;
            const auto bytes = std::filesystem::file_size(m_path.string() + suffix, error);
            if (!error)
              info.bytes += bytes;
            else if (error != std::errc::no_such_file_or_directory)
              info.complete = false;
          }
          if (clear && !db && info.bytes != 0)
            info.complete = false;
          if (callback)
            callback(info);
        },
        clear ? TaskKind::Maintain : TaskKind::Inspect
    );
  }
} // namespace nythera::metadata
