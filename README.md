# NytheraLib

NytheraLib provides the shared C++23 infrastructure for Nythera Shell and Files. Both applications use the remaining UI library (`nythera-lib`), Core, Config, Filesystem, Network and Imaging. Files also selects Discovery and all three metadata extractors. Headless applications can link the individual modules below.

## Build and install

On Arch Linux, build the package from a checkout using `makepkg -si` in `packaging/arch`. Pacman tracks the installed package and the applications’ dependency on it. For the testing AUR package, see the [AUR installation and maintainer guide](packaging/aur/README.md).

Local builds require CMake and the system header-only toml11 development package (4.4 or newer within v4) for comment-preserving configuration writes. toml++ remains the parser used by configuration loading, schema validation and StateStore.

The checksum engine requires GLib, libblake3 and libxxhash. The `nythera-checksum` pkg-config module provides the same implementation as a static archive for the privileged Files helper, which does not load the user-local NytheraLib shared object.

For coordinated development, use the repository `justfile`, which defaults to `debugoptimized` in `build-debug/` and installs into `$HOME/.local/opt/nythera-lib` (`libdir=lib`):

```sh
just configure
just build
just install debug
```

Other modes (`release`, `asan`) and maintenance recipes (`test`, `uninstall`, `clean`, `rebuild`, `format-code-check`, `lint`) follow the same mode conventions as Nythera Shell and Nythera Files.

To build and run NytheraLib's standalone unit test suite:

```sh
just test
```

Equivalent manual Meson commands for the user-local prefix:

```sh
meson setup build-debug --buildtype=debugoptimized --prefix="$HOME/.local/opt/nythera-lib" --libdir=lib
meson compile -C build-debug
meson install --no-rebuild -C build-debug
```

Set `PKG_CONFIG_PATH` to the chosen library directory’s `pkgconfig` directory when invoking Meson or `pkg-config` directly if your system does not search it by default (`just` in Nythera Shell and Nythera Files discovers `$HOME/.local/opt/nythera-lib/lib/pkgconfig` automatically when `nythera-lib` is not found elsewhere). Meson records the discovered library directory in the applications' build-time RUNPATH.

Meson installs these files under the specified prefix:

- `lib/libnythera_lib.so.2` for the remaining application infrastructure and `.so.1` for each extracted module, with the corresponding versioned files and linker symlinks
- `lib/pkgconfig/nythera-lib.pc` (including `assetsdir`), the module interfaces below and `nythera-checksum.pc`
- `include/nythera-lib/`, with shared C++ and Wayland protocol headers
- `share/nythera-lib/assets/`, with shared fonts (`NytheraDisplay-Regular.ttf`, `nythera-tabler.ttf`), Tabler glyph metadata (`tabler.json`), and shared library component translations (`translations/*.json`)

## Independently linkable modules

The change to the aggregate SONAME requires a coordinated rebuild of Shell and Files. Use matching branches and an isolated development prefix during migration.

| pkg-config dependency | Provides |
|---|---|
| `nythera-core` | Non-graphical utilities, logging, application paths, work scheduling and storage identity |
| `nythera-config` | TOML editing, source merging and monitoring, declarative schemas and state storage. Applications own their settings and defaults. |
| `nythera-filesystem` | Directory scanning, file watching, display formatting, desktop entries and icon resolution |
| `nythera-network` | HTTP, downloads, URI handling and URL opening |
| `nythera-discovery` | Network interface enumeration, Avahi, WS-Discovery, Nmap and result merging |
| `nythera-imaging` | CPU image decoding, encoding, resizing, effects, orientation and SVG loading |
| `nythera-metadata-core` | Basic file attributes, request scheduling, cancellation, SQLite caching and capability queries |
| `nythera-metadata-documents` | Text, PDF and office documents via Poppler GLib, libarchive and libxml2 |
| `nythera-metadata-media` | Audio and video metadata via FFmpeg |
| `nythera-metadata-images` | Image dimensions and EXIF via GdkPixbuf and Exiv2 (0.28 or newer) |

Filesystem, Network, Discovery and Imaging each require only Core from Nythera. Network exposes libcurl through its HTTP header. Discovery uses curl and libxml2 internally. Imaging can run without a display or GPU context. For example, use `pkg-config --cflags --libs nythera-imaging` to build an image converter.

Each extractor's pkg-config interface includes Metadata Core, which includes Core. Link the extractors you use and pass the same selection to the service and capability checks. For example, a consumer of `nythera-metadata-images` can use the following with its own cache path, file path and MIME type.

```cpp
#include "core/files/metadata/service.h"

using namespace nythera::metadata;
const Extractors selected{imageExtractor()};
Service service(cachePath, {}, selected);
const bool supported = supportsExtendedMetadata(path, mime, selected);
```

An empty selection provides only basic file attributes. Capability checks never open the file. The build still requires the full set of development dependencies. Text normalization is adapted from [Luciole](https://github.com/noctalia-dev/luciole) under the MIT licence included with NytheraLib.

## Awakening preview

Build and run the standalone Wayland preview from the NytheraLib checkout.

```sh
meson compile -C build-debug -j2 awakening-preview
NYTHERA_LIB_ASSETS_DIR="$PWD/assets" ./build-debug/awakening-preview
```

The preview shows the horizontal switch and radial toggle at enlarged and compact sizes. Pass `--checked` to start with the full glyph visible. Click or use Tab and Space to activate a control. Press D to toggle disabled states and Esc to close the preview.

Consumers can include `ui/controls/awakening_toggle.h` and attach an `AwakeningToggle` to their scene. Both variants use the current palette and the scene's animation manager. Set custom geometry with `setDimensions` and the duration in milliseconds with `setAnimationDuration`.

## Coordinated development and rebuild discipline (`0.x`)

See [VERSION](VERSION) and [meson.build](meson.build) for the current library release and SONAME. Shell and Files declare a minimum library version in their Meson and package files. Keep coordinated development on `dev`. AUR snapshots use `testing` and application `main` stays untouched. An incompatible binary interface outside coordinated `dev` iteration requires a version and SONAME change and compatibility coordination with affected consumers.

NytheraLib exports a wide C++23 header surface. Follow these rebuild rules whenever a change can affect consumers.

1. **Build and install order:** Always build and install `nythera-lib` (`just build` then `just install debug`) before configuring, building, or running tests in `nythera-shell` or `nythera-files` against library changes.
2. **Implementation-only (`.cpp`) changes:** Changes confined to `.cpp` files that preserve exported signatures, class layouts, inline definitions, and binary compatibility only require rebuilding and reinstalling `nythera-lib`. Consumers do not need relinking; restart running `nythera` or `nythera-file-manager` processes to load the updated library.
3. **Header, layout, inline, or template changes:** Any change to installed `.h` files—including struct/class member layout, virtual table order, enums, function signatures, `inline` functions, or templates—requires rebuilding and reinstalling `nythera-lib` and then rebuilding **both** `nythera-shell` and `nythera-files` (or at least every consumer whose build includes the modified interfaces).
4. **Compiler, standard library, and ABI-affecting configuration changes:** Non-release builds (`debug` and `debugoptimized`) enable standard-library assertions (`-D_GLIBCXX_ASSERTIONS` or `-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE`), while `release` disables them. Switching between `release` and non-release modes, enabling sanitizers (`asan`), or upgrading the C++ compiler/standard library can alter ABI boundaries; rebuild `nythera-lib`, `nythera-shell`, and `nythera-files` consistently together.
5. **When running applications must restart:** Already-running processes keep the previously loaded library mapped in memory. Restart `nythera` or `nythera-file-manager` after reinstalling `nythera-lib` (and after rebuilding the consumer when headers/ABI changed) to exercise updated code.
6. **Risks of stale libraries or headers:** Forgetting `just install debug` after editing `nythera-lib` causes consumers to compile against stale installed headers and test/run against the old shared library. Conversely, reinstalling `nythera-lib` after a header layout change without rebuilding Shell and Files risks ODR violations, symbol errors, or memory corruption/crashes at runtime.

NytheraLib owns and resolves the shared fonts, Tabler glyph metadata, and shared component translations (`paths::sharedAssetPath()`), while each application supplies and resolves its own application-specific assets and translations (`paths::assetPath()`). Validate shared library translation keys with `python3 tools/i18n-check.py`.
