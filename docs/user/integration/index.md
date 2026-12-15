# Consumer integration

Select the NytheraLib modules your application uses through pkg-config. Each shared library exports its public dependencies. For example, a wallpaper tool can decode an image without linking the window system.

```meson
imaging = dependency('nythera-imaging', method: 'pkg-config',
  version: '>=0.7.0', static: false, allow_fallback: false)
executable('converter', 'converter.cpp', dependencies: imaging)
```

## Module selection

Shell and Files use the following nine modules at version 0.7.0 or newer.

| pkg-config module | Purpose |
| --- | --- |
| `nythera-core` | Identity, shared assets, logging, scheduling and CLI utilities |
| `nythera-config` | TOML, schema, monitoring and persistent state |
| `nythera-filesystem` | Directories, file changes, desktop entries and checksums |
| `nythera-network` | HTTP and downloads |
| `nythera-imaging` | CPU image decoding, resizing, encoding and effects |
| `nythera-theme` | Appearance settings and palette resolution |
| `nythera-gui` | Wayland, EGL/GLES, input, text and the scene graph |
| `nythera-widgets` | Controls, layouts and general icons |
| `nythera-filedialogs` | File selection, file icons and thumbnails |

Files also uses `nythera-discovery` for network browsing and `nythera-metadata-core` with `nythera-metadata-documents`, `nythera-metadata-media` and `nythera-metadata-images`. A consumer can select any subset of the extractors. See [System and file services](../api/services.md).

Filesystem also installs the standalone checksum archive. The Files admin helper uses this interface to avoid loading user-local shared libraries.

```meson
checksum = dependency('nythera-checksum', method: 'pkg-config',
  version: '>=0.7.0', allow_fallback: false)
```

## Application identity and assets

Call `setApplicationRuntimeIdentity()` from `app/application_identity.h` before resolving application assets. Supply your own application ID, name, lock scope, private asset directory and markers. Use application-specific scope strings for configuration and state.

Core owns fonts, Tabler glyph metadata and shared control translations under `share/nythera-lib/assets/`. Query the installed path with `pkg-config --variable=assetsdir nythera-core`. Use `paths::sharedAssetPath()` for shared assets and `paths::assetPath()` for your application's bundle. The respective overrides are `NYTHERA_LIB_ASSETS_DIR` and `NYTHERA_ASSETS_DIR`.

## Coordinated rebuilds

For local development, build Lib with `just build` and install it with `just install debug` before rebuilding Shell and Files. Outside `just`, add the chosen prefix's `lib/pkgconfig` directory to `PKG_CONFIG_PATH`. Clear Meson's cached dependencies when switching prefixes.

All modules use the same project version. Each has its own SONAME major. For the first modular installation, use a fresh prefix and rebuild both consumers. Existing aggregate binaries require their previous installation until the coordinated switch.

Rebuild both applications after public header, layout, template or ABI changes. Keep compiler settings and build modes consistent. ABI-compatible implementation changes only require rebuilding and installing the affected libraries. Running applications pick up the new libraries after a restart.
