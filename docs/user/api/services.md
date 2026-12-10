# System and File Services

NytheraLib provides shared application lifecycle, logging, OS utilities, file-management infrastructure, and library translations.

## Lifecycle and logging

- **`SingleInstanceLock`** (`src/app/single_instance_lock.cpp`) — display-scoped exclusive `flock` protecting against duplicate instances; restores `FD_CLOEXEC` on adoption so launched child processes do not inherit the lock descriptor across intentional restarts.
- **Logging** (`src/core/`) — supports size-based rotation alongside daily rotation; production Shell and Files route logs to `~/.local/state/nythera/<app>/logs/`. `installCrashDiagnostics()` and `fatalSignalHandler()` emit async-signal-safe backtraces to `stderr` and the crash log file descriptor before forwarding fatal signals to `systemd-coredump`.
- **Core utilities** (`src/core/`) — `inotify` watchers, async process execution, input helpers, and filesystem utilities.

## Shared file-management and metadata infrastructure

`src/filemanager/` and `src/core/files/` provide reusable file-management infrastructure while keeping application UI and privilege policy in Nythera Files:

- **Metadata extraction**: uses GdkPixbuf, Exiv2 (`>= 0.28`), FFmpeg, Poppler GLib, `libarchive`, and `libxml2` behind a private implementation boundary, storing extracted metadata in a caller-owned SQLite cache.
- **Text normalisation**: adapted from Luciole under the MIT licence (`LICENSE.luciole`).
- **Checksums (`nythera-checksum`)**: GLib + `libblake3` + `libxxhash` engine exposed both in `libnythera_lib.so` and as the static `nythera-checksum` pkg-config archive for privileged helpers.

## Shared translations (`i18n`)

`src/i18n/` loads shared library component translations from `share/nythera-lib/assets/translations/*.json`. Validate shared translation keys in the NytheraLib checkout with:

```sh
python3 tools/i18n-check.py
```
