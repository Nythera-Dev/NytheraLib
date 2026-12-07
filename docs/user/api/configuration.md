# Configuration and State

NytheraLib provides shared TOML configuration loading, schema validation, atomic comment-preserving write-back, and runtime state storage under `src/config/`.

## Scoped path resolution

`application_paths.h` resolves application-scoped directories under `nythera/`:

- `applicationConfigDir(Application)` — `~/.config/nythera/<app>/`
- `applicationStateDir(Application)` — `~/.local/state/nythera/<app>/`
- `applicationCacheDir(Application)` — `~/.cache/nythera/<app>/`
- `applicationDataDir(Application)` — `~/.local/share/nythera/<app>/`

Each root honours `NYTHERA_{CONFIG,STATE,CACHE,DATA}_HOME` before its `XDG_*_HOME` counterpart, followed by the standard home fallback. Override variables name the **parent** of `nythera/` (for example `NYTHERA_CONFIG_HOME=/tmp/profile` resolves `/tmp/profile/nythera/`).

Shared user configuration schemas live under `~/.local/share/nythera/shared/config-schemas/` (overridable via `NYTHERA_CONFIG_SCHEMAS_DIR`).

## Loading, validation, and atomic persistence

- **`ConfigService`** (`config_service.h`) — loads and merges `shared/theme.toml`, system defaults, application `*.toml` files, and `[include]` targets using `toml++`, runs schema validation and migrations (`config_migrations.h`), and watches files for live reload (`config_monitor.h`).
- **`toml_persistence.h` & `atomic_file.h`** — writes setting edits back to the winning TOML definition using `toml11` to preserve comments and formatting, performing atomic file replacement and writing through symlinks.
- **`StateStore`** (`state_store.h`) — persists non-configuration runtime state (window sizes, active wallpaper paths, history) separately in `state.toml`.
- **`config_export.h` & `config_credentials.h`** — supports merged or full-effective TOML export with `keep`, `omit`, or `blank` credential handling.
