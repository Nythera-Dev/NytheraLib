# NytheraLib

NytheraLib provides fourteen independently linkable C++23 modules. Nythera Shell and Files use Core, Config, Filesystem, Network, Imaging, Theme, GUI, Widgets and File Dialogs. Files also selects Discovery, Metadata Core and all three metadata extractors. A new application can start with any module and its prerequisites.

## Build and install

On Arch Linux, build the package from a checkout using `makepkg -si` in `packaging/arch`. The checkout recipe produces one `nythera-lib` package containing all fourteen shared libraries and their full runtime dependency set. Applications select the modules they use through pkg-config. For the testing AUR package, see the [AUR installation and maintainer guide](packaging/aur/README.md).

Local builds require Meson 1.11 or newer, CMake and the system header-only toml11 development package (4.4 or newer within v4) for comment-preserving configuration writes. toml++ remains the parser used by configuration loading, schema validation and StateStore.

The checksum engine requires GLib, libblake3 and libxxhash. The `nythera-checksum` pkg-config module provides the same implementation as a static archive for the privileged Files helper, which does not load the user-local NytheraLib shared object.

For coordinated development, use the repository `justfile`, which defaults to `debugoptimized` in `build-debug/` and installs into `$HOME/.local/opt/nythera-lib` (`libdir=lib`):

Clang with libstdc++ is NytheraLib's sole supported toolchain. Fresh local configurations use Clang, and release builds and the Arch and AUR recipes use LLD. Meson caches the compiler, so use a fresh build directory when switching a tree to Clang.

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
env CC=clang CXX=clang++ meson setup build-debug --buildtype=debugoptimized --prefix="$HOME/.local/opt/nythera-lib" --libdir=lib
meson compile -C build-debug
meson install --no-rebuild -C build-debug
```

For coordinated debug builds, the Shell, Files and Resonance recipes consult `tools/dev-pkg-config.py` in the sibling Lib checkout (override its location with `NYTHERA_LIB_DIR`). They use the install prefix and libdir configured in Lib's `build-debug` and refresh a stale Meson dependency path. Build and install Lib there first. Standalone checkouts retain normal pkg-config discovery.

For direct Meson use, pass `-Dpkg_config_path=/path/to/prefix/lib/pkgconfig` and use `--reconfigure --clearcache` when changing prefixes. Check the actual linked modules and live process mappings. A matching SONAME alone cannot identify a build.

Meson installs these files under the specified prefix:

- One shared object per module in `lib/`, with a linker symlink and an independently versioned SONAME
- One `lib/pkgconfig/nythera-<module>.pc` per module plus `nythera-checksum.pc`. Core exports `assetsdir`.
- `include/nythera-lib/`, with shared C++ and Wayland protocol headers
- `share/nythera-lib/assets/`, with shared fonts (`NytheraDisplay-Regular.ttf`, `nythera-tabler.ttf`), Tabler glyph metadata (`tabler.json`), and shared library component translations (`translations/*.json`)

## Independently linkable modules

The former aggregate library and pkg-config interface have been retired. Use a fresh prefix for the first modular build and rebuild both applications against that installation. Keep the previous prefix available to existing binaries until you switch both applications together.

| pkg-config dependency | Provides |
|---|---|
| `nythera-core` | Non-graphical utilities, logging, application paths, work scheduling, storage identity and URL opening |
| `nythera-config` | TOML editing, source merging and monitoring, declarative schemas and state storage. Applications own their settings and defaults. |
| `nythera-filesystem` | Directory scanning, file watching, display formatting, desktop entries and icon resolution |
| `nythera-network` | HTTP, downloads and URI handling |
| `nythera-discovery` | Network interface enumeration, Avahi, WS-Discovery, Nmap and result merging |
| `nythera-imaging` | CPU image decoding, encoding, resizing, effects, orientation and SVG loading |
| `nythera-metadata-core` | Basic file attributes, request scheduling, cancellation, SQLite caching and capability queries |
| `nythera-metadata-documents` | Text, PDF and office documents via Poppler GLib, libarchive and libxml2 |
| `nythera-metadata-media` | Audio and video metadata via FFmpeg |
| `nythera-metadata-images` | Image dimensions and EXIF via GdkPixbuf and Exiv2 (0.28 or newer) |
| `nythera-theme` | Palette generation, appearance resolution and animation settings |
| `nythera-gui` | Wayland, EGL/GLES, text, scene graph, input and wallpaper decoding |
| `nythera-widgets` | Reusable controls, layouts, general icons and dialogs |
| `nythera-filedialogs` | File selection, file artwork and thumbnail integration |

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

See [VERSION](VERSION) for the shared project version and [src/meson.build](src/meson.build) for the SONAME major of each module. Shell and Files declare a minimum library version in their Meson and package files. Keep coordinated development on `dev`. AUR snapshots use `testing` and application `main` stays untouched. An incompatible binary interface outside coordinated `dev` iteration requires a version and SONAME change and compatibility coordination with affected consumers.

NytheraLib exports a wide C++23 header surface. Follow these rebuild rules whenever a change can affect consumers.

1. **Build and install order:** Always build and install `nythera-lib` (`just build` then `just install debug`) before configuring, building, or running tests in Shell, Files or Resonance against library changes.
2. **Implementation-only (`.cpp`) changes:** Changes confined to `.cpp` files that preserve exported signatures, class layouts, inline definitions, and binary compatibility only require rebuilding and reinstalling `nythera-lib`. Consumers do not need relinking; restart running `nythera`, `nythera-file-manager` or `nythera-resonance` processes to load the updated library.
3. **Header, layout, inline, or template changes:** Any change to installed `.h` files—including struct/class member layout, virtual table order, enums, function signatures, `inline` functions, or templates—requires rebuilding and reinstalling `nythera-lib` and then rebuilding each affected consumer (Shell, Files and Resonance).
4. **Compiler, standard library, and ABI-affecting configuration changes:** Non-release builds (`debug` and `debugoptimized`) enable standard-library assertions (`-D_GLIBCXX_ASSERTIONS` or `-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE`), while `release` disables them. Switching between `release` and non-release modes, enabling sanitizers (`asan`), or upgrading the C++ compiler/standard library can alter ABI boundaries; rebuild `nythera-lib`, Shell, Files and Resonance consistently together.
5. **When running applications must restart:** Already-running processes keep the previously loaded library mapped in memory. Restart `nythera`, `nythera-file-manager` or `nythera-resonance` after reinstalling `nythera-lib` (and after rebuilding the consumer when headers/ABI changed) to exercise updated code.
6. **Risks of stale libraries or headers:** Forgetting `just install debug` after editing `nythera-lib` causes consumers to compile against stale installed headers and test/run against the old shared library. Conversely, reinstalling `nythera-lib` after a header layout change without rebuilding affected consumers risks ODR violations, symbol errors, or memory corruption/crashes at runtime.

NytheraLib owns and resolves the shared fonts, Tabler glyph metadata, and shared component translations (`paths::sharedAssetPath()`), while each application supplies and resolves its own application-specific assets and translations (`paths::assetPath()`). Validate shared library translation keys with `python3 tools/i18n-check.py`.
