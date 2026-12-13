# NytheraLib

NytheraLib provides the shared C++23 infrastructure for Nythera Shell and Files. The applications link to the installed shared library through the `nythera-lib` pkg-config module.

## Build and install

On Arch Linux, build the package from a checkout using `makepkg -si` in `packaging/arch`. Pacman tracks the installed package and the applications’ dependency on it. For the testing AUR package, see the [AUR installation and maintainer guide](packaging/aur/README.md).

Local builds require CMake and the system header-only toml11 development package (4.4 or newer within v4) for comment-preserving configuration writes. toml++ remains the parser used by configuration loading, schema validation and StateStore.

Metadata extraction uses GdkPixbuf, Exiv2 (0.28 or newer), FFmpeg (libavformat, libavcodec and libavutil), Poppler GLib, libarchive and libxml2. SQLite stores extracted metadata in a caller-owned cache. The public service header keeps those dependency APIs private. Text normalization is adapted from [Luciole](https://github.com/noctalia-dev/luciole) under the MIT licence included with NytheraLib.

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

- `lib/libnythera_lib.so.0.2.0`, with SONAME `libnythera_lib.so.0`
- `lib/libnythera_lib.so.0` and `lib/libnythera_lib.so` symlinks
- `lib/pkgconfig/nythera-lib.pc` (including `assetsdir`)
- `include/nythera-lib/`, with shared C++ and Wayland protocol headers
- `share/nythera-lib/assets/`, with shared fonts (`NytheraDisplay-Regular.ttf`, `nythera-tabler.ttf`), Tabler glyph metadata (`tabler.json`), and shared library component translations (`translations/*.json`)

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
2. **Implementation-only (`.cpp`) changes:** Changes confined to `.cpp` files that preserve exported signatures, class layouts, inline definitions, and binary compatibility only require rebuilding and reinstalling `nythera-lib`. Consumers do not need relinking; restart running `nythera` or `nythera-file-manager` processes to load the updated `libnythera_lib.so.0`.
3. **Header, layout, inline, or template changes:** Any change to installed `.h` files—including struct/class member layout, virtual table order, enums, function signatures, `inline` functions, or templates—requires rebuilding and reinstalling `nythera-lib` and then rebuilding **both** `nythera-shell` and `nythera-files` (or at least every consumer whose build includes the modified interfaces).
4. **Compiler, standard library, and ABI-affecting configuration changes:** Non-release builds (`debug` and `debugoptimized`) enable standard-library assertions (`-D_GLIBCXX_ASSERTIONS` or `-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE`), while `release` disables them. Switching between `release` and non-release modes, enabling sanitizers (`asan`), or upgrading the C++ compiler/standard library can alter ABI boundaries; rebuild `nythera-lib`, `nythera-shell`, and `nythera-files` consistently together.
5. **When running applications must restart:** Already-running processes keep the previously loaded `libnythera_lib.so.0` mapped in memory. Restart `nythera` or `nythera-file-manager` after reinstalling `nythera-lib` (and after rebuilding the consumer when headers/ABI changed) to exercise updated code.
6. **Risks of stale libraries or headers:** Forgetting `just install debug` after editing `nythera-lib` causes consumers to compile against stale installed headers and test/run against the old shared library. Conversely, reinstalling `nythera-lib` after a header layout change without rebuilding Shell and Files risks ODR violations, symbol errors, or memory corruption/crashes at runtime.

NytheraLib owns and resolves the shared fonts, Tabler glyph metadata, and shared component translations (`paths::sharedAssetPath()`), while each application supplies and resolves its own application-specific assets and translations (`paths::assetPath()`). Validate shared library translation keys with `python3 tools/i18n-check.py`.
