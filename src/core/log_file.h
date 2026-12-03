#pragma once

#include "core/log.h"

#include <filesystem>

// Zero retention selects the existing size-based rotation (1 MiB, one backup).
// Otherwise use dated files and retain this many local calendar days including today.
struct LogFileOptions {
  std::string_view application;
  std::string_view basename;
  unsigned dailyRetentionDays = 0;
};

void initLogFile(LogFileOptions options);
void initLogFile(LogFileOptions options, std::filesystem::path directory);
void setDiskLogLevel(LogLevel level);
void flushLogFile();
void installCrashDiagnostics();
void installGlibLogHandler();
[[nodiscard]] std::filesystem::path currentLogFilePath();
