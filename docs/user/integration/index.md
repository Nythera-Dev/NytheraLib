# Consumer Integration

Nythera Shell and Nythera Files link dynamically against NytheraLib via `pkg-config`.

## Meson dependency

In a consumer `meson.build`:

```meson
nythera_lib_dep = dependency('nythera-lib', method: 'pkg-config',
  version: ['>=0.1.0', '<0.2.1'], static: false, allow_fallback: false)
```

- **Nythera Shell** currently constrains `nythera-lib` to `>=0.1.0, <0.2.1`.
- **Nythera Files** currently constrains `nythera-lib` to `>=0.1.1, <0.2.1`.

Privileged helpers that must not load the user-local shared object can link the static `nythera-checksum` pkg-config module instead:

```meson
nythera_checksum_dep = dependency('nythera-checksum', method: 'pkg-config',
  static: true, allow_fallback: false)
```

When building outside `just`, set `PKG_CONFIG_PATH` to `<prefix>/lib/pkgconfig` (for example `$HOME/.local/opt/nythera-lib/lib/pkgconfig`) if `pkg-config` does not search that prefix by default.

## Runtime assets

NytheraLib owns shared fonts, Tabler glyph metadata (`tabler.json`), and shared control translations under `share/nythera-lib/assets/`:

- `paths::sharedAssetPath(...)` resolves shared library assets, honouring `NYTHERA_LIB_ASSETS_DIR` before the installed `assetsdir`.
- `paths::assetPath(...)` resolves application-owned assets, honouring `NYTHERA_ASSETS_DIR`.

## Coordinated rebuild and ABI discipline

NytheraLib exports a C++23 header surface under `soversion: '0'`:

- **Build and install order**: Always build and install `nythera-lib` (`just build && just install debug`) before building or testing Shell or Files against library changes.
- **Implementation-only `.cpp` changes**: When exported signatures, class layouts, inline functions, and templates are unchanged, consumers do not require relinking; restart running `nythera` or `nythera-file-manager` processes to map the updated `libnythera_lib.so.0`.
- **Header, layout, inline, or template changes**: Rebuild and reinstall `nythera-lib`, then rebuild both `nythera-shell` and `nythera-files`.
- **Build-type consistency**: Debug/development builds enable standard-library hardening (`_GLIBCXX_ASSERTIONS` or `_LIBCPP_HARDENING_MODE_EXTENSIVE`), whereas `release` disables it. Keep build modes consistent across `nythera-lib` and consumers.
