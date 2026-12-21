# Installation and Building

NytheraLib is built with **Meson** (`>= 1.11`), **Ninja**, and **Clang** with **libstdc++** in C++23 mode. Clang is the supported compiler. The release and Arch package configurations use LLD.

## Dependencies

- **Build tools**: Clang, LLD for release and package builds, Meson (`>= 1.11`), Ninja, CMake (for `toml11` discovery), `pkg-config`.
- **Configuration**: `tomlplusplus` (`toml++`) for loading/validation/state, and `toml11` (`>= 4.4`, `< 5`) for comment-preserving configuration writes.
- **Wayland and rendering**: `wayland-client`, `wayland-protocols`, `wayland-egl`, `freetype2`, `fontconfig`, `cairo`, `cairo-ft`, `pango` (`>= 1.50`), `pangocairo`, `pangoft2`, `harfbuzz`, `librsvg-2.0`, `xkbcommon`.
- **Core and networking**: `glib-2.0`, `gobject-2.0`, `gio-2.0`, `zlib`, `libcurl`, `md4c`, `nlohmann_json`.
- **Metadata and checksums**: `gdk-pixbuf`, `exiv2` (`>= 0.28`), FFmpeg (`libavformat`, `libavcodec`, `libavutil`), `poppler-glib`, `libarchive`, `libxml-2.0`, `sqlite3`, `libblake3`, and `libxxhash`.

## Build and install with `just`

For coordinated local development, `justfile` defaults to `debugoptimized` in `build-debug/` and installs into `$HOME/.local/opt/nythera-lib` (`libdir=lib`):

```sh
just configure
just build
just install debug
```

Run the unit test suite with:

```sh
just test
```

Other build modes (`release`, `asan`) and maintenance recipes (`uninstall`, `clean`, `rebuild`, `format-code-check`, `lint`) follow the same conventions across Nythera repositories.

## Manual Meson setup

```sh
env CC=clang CXX=clang++ meson setup build-debug --buildtype=debugoptimized --prefix="$HOME/.local/opt/nythera-lib" --libdir=lib
meson compile -C build-debug
meson install --no-rebuild -C build-debug
```

## Arch Linux packaging

The checkout recipe builds one `nythera-lib` package containing all fourteen modules and their development files. Pacman installs the external dependencies for the full set. Applications link individual modules through pkg-config.

```sh
cd packaging/arch
makepkg -si
```

## Installed layout

Installing NytheraLib places the following under the chosen prefix:

- `lib/libnythera_<module>.so` and its versioned shared library for each module
- `lib/pkgconfig/nythera-<module>.pc` for each module and `nythera-checksum.pc` for the static archive. Core exports `assetsdir`.
- `include/nythera-lib/` — public C++23 and Wayland protocol headers (plus `include/nythera-lib/detail/`)
- `share/nythera-lib/assets/` — shared fonts (`NytheraDisplay-Regular.ttf`, `nythera-tabler.ttf`), `tabler.json`, and shared library translations (`translations/*.json`)
