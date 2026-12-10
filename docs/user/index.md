# NytheraLib

NytheraLib (`0.3.0`, SONAME `libnythera_lib.so.0`) is the shared C++23 infrastructure library powering **Nythera Shell** and **Nythera Files**. Applications link against it via the `nythera-lib` pkg-config module (and `nythera-checksum` for static checksum helpers).

NytheraLib is application-agnostic: it provides rendering, Wayland surface wrappers, reusable UI controls, configuration and state persistence, semantic theming, logging, instance locking, and shared file-management utilities without depending on either Shell or Files.

## Documentation

- [Installation and building](getting-started/installation.md) — system dependencies, Arch Linux packaging, `just` targets, and manual Meson setup.
- [Consumer integration](integration/index.md) — Meson `nythera-lib` and `nythera-checksum` integration, runtime asset resolution, and ABI/rebuild discipline.
- [Configuration and state](api/configuration.md) — `ConfigService`, `StateStore`, XDG/`NYTHERA_*_HOME` path resolution, and comment-preserving TOML writes.
- [Theming and palettes](api/theming.md) — `ThemeService`, semantic palette roles, wallpaper colour extraction, and shared nebula haze.
- [UI and rendering](api/ui-rendering.md) — Wayland/EGL scene graph, `Flex`/`Box` layout, Pango/Cairo text, shared controls, and deferred callback ownership.
- [System and file services](api/services.md) — `SingleInstanceLock`, logging, `core/` utilities, metadata/thumbnail infrastructure, `nythera-checksum`, and shared `i18n`.
- [CLI and IPC](api/cli-ipc.md) — typed command descriptors and shared configuration schema installation.
