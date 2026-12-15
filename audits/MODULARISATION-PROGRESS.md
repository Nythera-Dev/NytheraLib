# NytheraLib modularisation

15 December 2026 · Phase 4 complete. Stopped for maintainer review.

## Phase 1 · 14 December 2026

All three local `modularisation` branches start from `dev`. Lib started at `d22622e`, Shell at `5952ffc6b` and Files at `d86c1be`. Only Lib needs Phase 1 changes. Existing unrelated working changes remain outside this commit.

## Baseline and outcome

- The architecture decision and dependency analysis already exist. The eleven areas have fourteen Meson ownership groups in [src/meson.build](../src/meson.build). The build still emits the existing aggregate library and standalone checksum archive. The TOML editor stays private. Image and media extraction still share one translation unit.
- Pre-change debug builds on this host (bytes / direct ELF dependencies): Lib 91,332,632 / 40, Shell 98,654,000 / 31, Files 30,293,816 / 21. Shell and Files use `libnythera_lib.so.1`. The PAM, properties and admin helpers have no dynamic dependency on it. One running Shell snapshot measured 249,366 KiB PSS. Files was closed. No applications were launched for timings.
- The incremental before/after comparison includes the same pre-existing local edits. All 229 C++ sources and 318 headers are accounted for once (312 installed source headers, six private). Meson retained 109 targets, 338 installation entries, both pkg-config files and 77 test registrations. The SONAME, direct dependency set and 10,468 defined dynamic symbol names/types match. The same 1,364 Shell and 790 Files undefined names match Lib exports.

- The isolated Phase 1 checkout passed `just build`, all 77 tests, the preview build and `just validate-changes`. The disposable debug installation contained 409 regular files (97,908,114 bytes). Two link probes used its pkg-config modules. The public probe linked Lib and the checksum probe remained independent. No shared-prefix installation or restart.

## Phase 2 · Core and Metadata extraction

Continued from Lib `2de17f6`. The corresponding Shell commit is `b8cf92cbb` and Files is `4281754` on their local `modularisation` branches.

- Core owns shared non-graphical utilities including work scheduling and storage identity. Metadata Core owns requests, scheduling integration, capability dispatch and caching. Each extractor has its own shared library and pkg-config interface. The caller selects descriptors for both capability checks and service work. Cache keys include the selection, so previously cached entries will be recomputed.
- Files selects all three extractors. Shell uses Core without metadata. The remaining library still owns UI and other services, including theme-dependent CLI completion. The standalone checksum archive remains available to the admin helper.
- Project version stays at 0.7.0. The five new libraries start at SONAME major 1. The remaining library moves to major 2 because symbols moved out. Use matching builds for the eventual coordinated switch.

### Dependency measurements

Counts show direct ELF dependencies including Nythera, then distinct external libraries reachable recursively via `DT_NEEDED`, excluding Nythera. The baseline uses the existing debug binaries on this host. Direct counts match Phase 1. Lib and Files debug byte sizes had changed since that snapshot, so these are dependency comparisons only.

| Binary | Before direct / external | Phase 2 direct / external |
| --- | ---: | ---: |
| Remaining nythera-lib | 40 / 172 | 33 / 86 |
| Shell | 31 / 194 | 32 / 118 |
| Files | 21 / 174 | 26 / 174 |
| nythera-core | — | 8 / 15 |
| nythera-metadata-core | — | 10 / 16 |
| nythera-metadata-documents | — | 10 / 83 |
| nythera-metadata-media | — | 8 / 138 |
| nythera-metadata-images | — | 6 / 48 |

Module rows measure each shared object independently. Counts overlap. Shell drops 76 external libraries while Files retains the complete extractor set. PAM, properties and admin helpers still load no Nythera shared libraries. These measurements establish no RAM, startup or installation savings.

### Validation and handoff

- Isolated debug builds and `just validate-changes` passed in all three repositories, excluding unrelated local edits. Both consumers built against the same disposable installation. All 77 Lib tests passed and the preview linked.
- Five external pkg-config consumers compiled and ran independently. Core and Metadata Core needed no extractors. Each extractor consumer reported only its selected capabilities and linked without sibling extractors or the remaining library.
- Shell passed `format_units` and `i18n_supported_languages`. Files passed `properties_extended_metadata`. Its `performance_management` test initially timed out at the generic wait assertion, then passed alone and alongside the properties test in ten serial and five parallel repetitions. The original assertion did not identify the wait. See the follow-up below.
- No shared-prefix install, live application check or visual acceptance. Application ownership, configuration, remaining public API work and packaging stay pending under the approved plan. No Phase 3 work, merge, push or release.

### Phase 2 follow-up · Files scheduling test

Files commit `10452a0` corrects four races in `tests/performance_management_test.cpp`. Workers could reach a checkpoint before `copy()` returned the ID used by the test callback. This also reproduced before extraction. The test now sets the observer before submitting each affected transfer and clears it before unrelated work. Production code, assertions and timeouts are unchanged.

Against Lib `0bc2d00` in a disposable debug installation, `just validate-changes` passed. Meson passed 100/100 serial runs of `performance_management` and 90/90 runs with three concurrent processes pinned to one CPU. Stopped for maintainer review before Phase 3.

## Phase 3 · Application ownership and configuration

- Shell `6cecdfc08` owns its configuration model, defaults, resolution, migrations, serialization, CLI schemas, completion providers, window metadata and theme mutations. Eight related tests moved from Lib.
- Files `ad9f3a8` owns its settings validation and reads inherited appearance and keybinds without Shell services. The reader watches shared, legacy and split sources, including wallpaper state, without migrating profiles or changing permissions. Files overrides remain local.
- Lib exposes `nythera-config` (`libnythera_config.so.1`) with Core and toml++ as public requirements. Generic CLI generation lives in Core. Applications supply resource markers, identity and font policy. Shared appearance consumers use a read-only provider.
- All three debug builds and `just validate-changes` passed. Lib passed 69 tests and linked the preview, Files passed 72 tests and Shell passed 20 focused tests. Installed-header probes used Config alone and Theme with a standalone provider. Bash, Zsh and Fish completions matched the Phase 2 outputs byte for byte and passed syntax checks.
- Isolated debug installation only. Unrelated working edits excluded. No live or visual acceptance. Stop for maintainer review before Phase 4.
- GCC warned about `-Wfree-nonheap-object` at the unchanged vector comparison in `tests/stage2_settings_behaviour_test.cpp:206` in Files. The test passed. The cause of the warning is unconfirmed.

## Phase 4 · Independent services

- Continued from Lib `96b5c0a`. Shell `588caf66f` selects Filesystem, Network and Imaging. Files `55ffa37` also selects Discovery and retains all extractors. No application source changes were necessary.
- The four services each have their own shared library (SONAME major 1) and pkg-config interface. Each uses Core alone from Nythera. Discovery calls curl directly for WS-Discovery and keeps XML processing out of Network. Core owns the neutral colour primitives and shared SVG path check. Imaging handles CPU image work, with private SVG functions available to the remaining thumbnail service.
- Measured as in Phase 2, with a fresh Phase 3 baseline on this host. Both application comparisons use the same compiled objects and the respective phases’ Meson link commands and libraries. Counts are direct / recursive external dependencies.

| Binary | Phase 3 | Phase 4 |
| --- | ---: | ---: |
| Remaining nythera-lib | 33 / 86 | 30 / 86 |
| Shell | 33 / 118 | 36 / 118 |
| Files | 27 / 176 | 31 / 176 |
| nythera-filesystem | — | 8 / 15 |
| nythera-network | — | 9 / 37 |
| nythera-discovery | — | 10 / 40 |
| nythera-imaging | — | 16 / 56 |

- External sets are unchanged for both apps and the remaining library. Network avoids libxml2. Imaging runs headlessly but still pulls in X11 libraries via its graphics dependencies. Shell loads neither Discovery nor Metadata. PAM, admin and properties helpers remain independent of Nythera shared libraries.
- Isolated debug builds, the preview link and `just validate-changes` passed. Lib passed 69 tests, Files 72 and Shell 13 focused tests. Four external probes compiled all 31 service headers and ran with just Core and one service installed apiece. No Phase 3 strong dynamic symbol names were lost across the libraries.
- GCC warnings in Files’ archive code and settings test and Shell’s Umbriel JSON conversions also reproduced against Phase 3. The settings warning was confirmed as an inlining-related false positive during Phase 3 review. No live install, restart or visual acceptance. Stopped for maintainer review before Phase 5.
