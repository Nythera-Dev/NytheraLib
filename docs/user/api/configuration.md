# Configuration and State

NytheraLib provides shared TOML configuration loading, schema validation, atomic comment-preserving write-back, and runtime state storage under `src/config/`.

## Scoped path resolution

`application_paths.h` resolves directories under `nythera/` using an application-supplied scope string.

- `applicationConfigDir(scope)` — `~/.config/nythera/<app>/`
- `applicationStateDir(scope)` — `~/.local/state/nythera/<app>/`
- `applicationCacheDir(scope)` — `~/.cache/nythera/<app>/`
- `applicationDataDir(scope)` — `~/.local/share/nythera/<app>/`

Each root honours `NYTHERA_{CONFIG,STATE,CACHE,DATA}_HOME` before its `XDG_*_HOME` counterpart, followed by the standard home fallback. Override variables name the **parent** of `nythera/` (for example `NYTHERA_CONFIG_HOME=/tmp/profile` resolves `/tmp/profile/nythera/`).

Shared user configuration schemas live under `~/.local/share/nythera/shared/config-schemas/` (overridable via `NYTHERA_CONFIG_SCHEMAS_DIR`).

## Loading, validation, and atomic persistence

The `nythera-config` module provides source loading, merge tracking, monitoring, declarative schema helpers, atomic TOML persistence and `StateStore`. Applications choose scopes, source order, defaults, migrations and validation rules.

Shell owns `ConfigService`, settings export, credential handling and the Shell schema. Files owns its preferences and validation and can inherit shared appearance settings. Applications pass resolved appearance values to Theme through `AppearanceProvider`.

Use `toml_persistence.h` for comment-preserving updates and `StateStore` for runtime state such as window sizes and history.
