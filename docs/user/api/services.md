# System and File Services

NytheraLib provides shared application lifecycle, logging, OS utilities, file-management infrastructure, and library translations.

## Lifecycle and logging

- **`SingleInstanceLock`** (`src/app/single_instance_lock.cpp`) — display-scoped exclusive `flock` protecting against duplicate instances; restores `FD_CLOEXEC` on adoption so launched child processes do not inherit the lock descriptor across intentional restarts.
- **Logging** (`src/core/`) — supports size-based rotation alongside daily rotation; production Shell and Files route logs to `~/.local/state/nythera/<app>/logs/`. `installCrashDiagnostics()` and `fatalSignalHandler()` emit async-signal-safe backtraces to `stderr` and the crash log file descriptor before forwarding fatal signals to `systemd-coredump`.
- **Core utilities** (`src/core/`) — `inotify` watchers, async process execution, input helpers, and filesystem utilities.

## Shared file-management and metadata infrastructure

`src/filemanager/` and `src/core/files/` provide reusable file-management infrastructure while keeping application UI and privilege policy in Nythera Files:

- **Metadata extraction**: `nythera-metadata-core` provides attributes, scheduling and a caller-selected SQLite cache. Link `nythera-metadata-documents`, `nythera-metadata-media` or `nythera-metadata-images` as needed. Pass the same extractor selection to the service and capability queries.
- **Text normalisation**: adapted from Luciole under the MIT licence (`LICENSE.luciole`).
- **Checksums (`nythera-checksum`)**: GLib + `libblake3` + `libxxhash` engine exposed both in `nythera-filesystem` and as the static `nythera-checksum` pkg-config archive for privileged helpers.

## Shared translations (`i18n`)

`src/i18n/` loads shared library component translations from `share/nythera-lib/assets/translations/*.json`. Validate shared translation keys in the NytheraLib checkout with:

```sh
python3 tools/i18n-check.py
```
