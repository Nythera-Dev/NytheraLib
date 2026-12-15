# NytheraLib

NytheraLib provides fourteen C++23 shared libraries. Each has its own pkg-config interface and ABI version. Applications can select modules independently. Privileged helpers can link the standalone checksum archive.

Nythera Shell and Files share rendering, Wayland surfaces, controls, theme resolution, persistence, logging and file services. Each application supplies its identity, configuration policy and private assets.

## Documentation

- [Installation and building](getting-started/installation.md) — system dependencies, Arch Linux packaging, `just` targets, and manual Meson setup.
- [Consumer integration](integration/index.md) — module selection with Meson and pkg-config, runtime asset resolution, and ABI/rebuild discipline.
- [Configuration and state](api/configuration.md) — application-owned schemas, `StateStore`, XDG/`NYTHERA_*_HOME` path resolution, and comment-preserving TOML writes.
- [Theming and palettes](api/theming.md) — `ThemeService`, semantic palette roles, wallpaper colour extraction, and shared nebula haze.
- [UI and rendering](api/ui-rendering.md) — Wayland/EGL scene graph, `Flex`/`Box` layout, Pango/Cairo text, shared controls, and deferred callback ownership.
- [System and file services](api/services.md) — `SingleInstanceLock`, logging, `core/` utilities, metadata/thumbnail infrastructure, `nythera-checksum`, and shared `i18n`.
- [CLI and IPC](api/cli-ipc.md) — typed command descriptors and application-owned handlers.
