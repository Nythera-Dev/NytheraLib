# NytheraLib modularisation

15 December 2026 · Phase 9 complete. Modular Lib and Files published to AUR. Shell remains development-only.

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

## Phase 5 · Graphical module boundaries

- Continued from accepted Phase 4 (Lib `d2503b2`, Shell `588caf66f`, Files `55ffa37`). Shell `72429a2a1` and Files `65d4fcd` select the four graphical modules. The build now produces 14 shared libraries. Theme, GUI, Widgets and File Dialogs each start at SONAME major 1. The aggregate binary and pkg-config interface are retired. Project version remains 0.7.0.
- Theme owns local appearance, palette generation, colourisation, animation timing and reduced motion. GUI owns Wayland, rendering, the scene graph and the wallpaper decoder. Shell, Files and the picker supply the decoder and HTTP download callback. Shell retains theme actions and IPC. Config reads neutral colour roles and date validation without including presentation headers.
- Widgets owns general themed icons and glyph fallback. File Dialogs adds file artwork, directory metadata, symlink emblems, file selection and thumbnail integration. Shell private WebP and Files freedesktop PNG caching are unchanged. Imaging retains Cairo and librsvg.
- Core supplies the GIO URL launcher so calendar links do not require HTTP. Filesystem owns the shared checksum implementation and exports its GIO requirement. The standalone checksum archive remains available for helpers.

### Dependency measurements

Direct / distinct recursive external ELF dependencies measured as in Phase 2. Phase 4 application figures are from the accepted record above. The old aggregate was also rebuilt locally. Module counts overlap.

| Binary | Phase 4 | Phase 5 |
| --- | ---: | ---: |
| Remaining nythera-lib | 30 / 86 | retired |
| Shell | 36 / 118 | 39 / 118 |
| Files | 31 / 176 | 34 / 176 |
| nythera-core | 8 / 15 | 8 / 15 |
| nythera-filesystem | 8 / 15 | 10 / 18 |
| nythera-network | 9 / 37 | 6 / 37 |
| nythera-theme | — | 10 / 20 |
| nythera-gui | — | 23 / 66 |
| nythera-widgets | — | 13 / 67 |
| nythera-filedialogs | — | 16 / 67 |

Both applications still use Network. Each replaces one direct link with four. Shell still omits Discovery and Metadata. PAM, admin and properties helpers load no Nythera shared libraries. No runtime performance or memory savings were measured.

### Validation and handoff

- Four external consumers compiled and ran with only the installed headers, pkg-config files and shared objects of their selected module and its prerequisites. Theme resolved a local palette without Network, Imaging or GUI. GUI and Widgets constructed disconnected toplevels. Widgets used a button and themed icon without File Dialogs. The dialog probe constructed a file view and file icon. No module required Shell symbols.
- The strong dynamic symbol comparison against Phase 4 found only the expected replacements of the two HTTP-bound constructors and the private wallpaper worker signature. Use matching builds together.
- Isolated debug builds and `just validate-changes` passed in all three repositories. The preview linked. Lib passed 70 tests, Files passed 72 and Shell passed 14 focused tests. The narrower links exposed a missing public GIO requirement for the checksum header. A menu fallback assertion still expected FileIcon. The updated test checks the general component, excludes FileIcon and retains geometry and glyph checks. A new Theme test covers fallback, injected decoding, caching and late downloads.
- Previously recorded GCC warnings recurred in Files archive code, its stage 2 settings test and Shell Umbriel conversions. No new validation blockers. Existing working edits were excluded. The local Lib suite grouping also configured with all 70 tests registered.
- Disposable installation only. The live prefix and Dev launchers were untouched. Visual acceptance and live integration remain with the maintainer. Stop here before Phase 6. Packaging and publication automation have not been migrated. No merge, push or release.

## Phase 6 · 15 December 2026

### Packaging and consumer transition

- Lib `aaacc62`, Files `55d0707` and Shell `8b0b91039` are local on `modularisation`. Files pins the full Lib implementation SHA. The accompanying Lib coordination record pins the full Files successor for the current 0.7.0 source version. Preserve these commits in history or refresh and revalidate both pins before promotion.
- The `nythera-lib-git` package base builds fourteen module packages. Checkout names omit `-git`. No aggregate binary, compatibility provider or metapackage remains. Core replaces the former aggregate and owns shared resources. Filesystem owns the static checksum archive and its pkg-config file. The extractor packages use Metadata Core's public interface. Tagged header installation requires Meson 1.11. Building the source package still requires the full build dependency set.
- Files selects all fourteen modules and declares Cairo directly in Meson and both recipes. Shell selects nine and resolves shared assets via Core. Both declare libglvnd for GLES. Shell also declares glibc and libwireplumber directly. No source changes to rendering, application lifecycle or helpers.
- The lightweight publisher distinguishes the AUR base from its outputs, checks providers and paired module dependencies, and preserves Release Please, VERSION-pkgrel and same-revision retries. The first split requires an unpublished coordinated Files successor. Promotion checks the exact published Lib revision and all fourteen outputs before Files. Shell stays outside the active release set.

### Local validation and limits

- Built isolated Arch-configured snapshots of Lib and both consumers against one staged Lib prefix. Ran both sets of makepkg packaging functions on those build trees with source fetching and dependency installation disabled. All 451 staged Lib files and symlinks were owned exactly once across fourteen packages. The checkout repackage passed on repeat after a transient fakeroot diagnostic. Archive ownership checks found no non-root entries.
- Disposable fakeroot pacman roots used copied local package records. With synthetic old aggregate and Files packages installed, a Lib-only upgrade failed on both old dependencies. A single transaction replacing them with all modules and Files succeeded. Five absent GVfs backends (AFC, DNS-SD, GPhoto2, MTP and NFS) were assumed installed only in that transaction. They remain required. A separate Shell root needed only nine modules. Media Metadata installed and resolved with only Core and Metadata Core as Nythera prerequisites.
- Packaged Files and Shell had 34 and 39 direct ELF dependencies respectively, including 14 and 9 Nythera modules. All installed module and application relocations resolved. Files directly needs libcairo.so.2. Admin and properties helpers loaded no Nythera shared objects. Checked pkg-config discovery, both Shell asset lookups, shared fonts and translations, policy paths, permissions and desktop validation (existing FileManager category hint).
- All 86 local automation tests passed, including incomplete sets, wrong SONAME ownership, version changes, exact successor and retry checks. Generated Lib and Files metadata matched makepkg, including a simulated same-version pkgrel increment and retry. Checked workflow YAML and embedded Bash syntax, ShellCheck, isolated `just validate-changes` in all three repositories and diff whitespace. Unrelated working edits stayed outside the commits.
- This was local validation, without a clean networked Arch build, hosted workflow, AUR publication, shared-prefix installation or launch. Old application binaries still require the aggregate. Switch installed applications and packages together. Live acceptance remains with the maintainer. Shell's existing manual CI references legacy reusable workflow inputs and was not run or enabled for publication. Stop for review before Phase 7. No merge, push or release.

### Phase 6 follow-up · 15 December 2026

- Supersedes the first-split upgrade instructions above. Existing AUR users remove dependent applications and the aggregate, then reinstall after coordinated publication. Removed Core’s automatic replacement and the special first-split successor lookup. Kept conflicts, ordinary version-scoped coordination, revision and output checks, retries, Meson 1.11, Shell versioning and dormant build and reuse tools. Shell publication remains disabled.
- Each module declares its own Meson SONAME major. All actual majors remain 1. Metadata validation pairs dependencies with their individual providers. Package checks read the installed ELF SONAME. Source comparisons accept numeric package releases on dependency floors while Release Please still requires source versions. Package ordering and retry logic are unchanged.
- Built the AUR recipes from local snapshots in separate disposable x86_64 Arch base-devel containers. Normal makepkg dependency resolution and pacman installation passed with all five previously missing GVfs backends. Lib installed 14 modules, Files used 14 and Shell used 9. Checked package contents, ownership, pkg-config, ELF relocations, assets, policies and helper isolation. Arch-generated Lib metadata matched the tracked file. An isolated Metadata Media ABI 7 rebuild passed repackaging, installation and validation alongside ABI 1 modules.
- Also built and installed the checkout recipes for Lib, Files and Shell with the same module counts. The base image’s initial keyring upgrade hook lacked a local signing key. Initialised the disposable keyrings and reinstalled the keyring package. All four pacman databases passed integrity checks with signature verification enabled. Existing Shell conversion warnings and the Files desktop category hint remain.
- All 90 automation tests, ShellCheck, isolated `just validate-changes` and diff checks passed. No live installation, launch, hosted workflow, merge, push or release. Stop for maintainer review before Phase 7.

## Phase 7 · 15 December 2026

### Final integration

- Started from the accepted Phase 6 follow-up (Lib `383359e`, Files `55d0707`, Shell `8b0b91039`). Both application resolvers previously accepted a graphical subset even when Network was unavailable. They now check every required interface at the Meson floor. A complete existing installation wins. If it is incomplete, a complete local installation takes precedence. Verified missing and outdated interfaces individually for Shell (9) and Files (14 plus static checksum), including the resolved prefixes.
- Updated the shared asset layout test to use Core. The full Shell suite exposed an obsolete `ShellConfig::ShadowConfig` reference in the dock icon shadow test. The test now uses the shared type with the same assertions. Updated developer and user guidance, the Lib project context in `AGENTS.md` and the Knowledge Base. The agreed package model, ABI majors, release commands and disabled Shell AUR publication are unchanged.

### Final dependency measurements

Direct ELF dependencies include Nythera. Recursive counts exclude Nythera and the vDSO. The existing aggregate binaries were remeasured against the same host libraries as the modular debug builds. Compare with the original Phase 2 baseline above. Today's aggregate closure is two external libraries larger for each application.

| Binary | Aggregate direct / external today | Modular direct / external | Direct Nythera modules |
| --- | ---: | ---: | ---: |
| Shell | 31 / 196 | 39 / 118 | 9 |
| Files | 21 / 176 | 34 / 176 | 14 |
| PAM helper | — | 4 / 8 | 0 |
| Admin helper | — | 9 / 18 | 0 |
| Properties helper | — | 5 / 7 | 0 |

| Module | Direct / external | Module | Direct / external |
| --- | ---: | --- | ---: |
| Core | 8 / 15 | Config | 8 / 16 |
| Filesystem | 10 / 18 | Network | 6 / 37 |
| Discovery | 10 / 40 | Imaging | 16 / 56 |
| Metadata Core | 10 / 16 | Metadata Documents | 10 / 83 |
| Metadata Media | 8 / 140 | Metadata Images | 6 / 48 |
| Theme | 10 / 20 | GUI | 23 / 66 |
| Widgets | 13 / 67 | File Dialogs | 16 / 67 |

The complete debug prefix contained 423 regular files totalling 83,102,178 bytes (Phase 1 snapshot 409 files, 97,908,114 bytes). Debug symbols and host dependencies can change. These are snapshot measurements. No live startup, PSS or package size improvement is inferred.


### Validation and handoff

- Files `d08cee0` and Shell `0a8185091` use the final module resolvers. Lib’s coordination record now points to that exact Files successor. The minimum Lib revision in Files is still `aaacc62`. Preserve ancestry and recheck version-scoped coordination at promotion. Shell stays outside publication.
- Isolated debug builds and the preview linked successfully. All installed modules, consumers and helpers passed relocation checks. Fourteen external probes compiled and ran with just the selected interface and its prerequisites. Metadata probes verified extractor capability boundaries. A separate Theme consumer supplied its own identity and configuration scope, found the relocated fonts and applied a local palette without GUI or Network.
- All 70 Lib, 72 Files, 189 Shell and 90 automation tests passed on final runs. Shell’s separately declared integration executables now share the test identity fixture. This restored private translations in Polkit and UPower tests. The Files archive-content assertion at `tests/file_manager_search_filters_test.cpp:303` failed once, then passed five repetitions, ten fresh fixtures with the original allocator perturbation and a full suite rerun. Cause unconfirmed. No search code, assertions or timeouts changed.
- `just validate-changes` passed on the isolated changes in each code repository. Checked Shell Markdown, resolver ShellCheck, package coordination, documentation links and diff hygiene. The accepted Phase 6 Arch builds cover the unchanged recipes. No new package build, hosted workflow or publication was performed.
- The live development prefix and both running applications still use the aggregate. Keep the old runtime available until the authorised coordinated installation, rebuild and switch. Maintainer review should cover Files standalone and inherited appearance, preferences, previews and helpers, Shell themes, controls, shortcuts and file picker integration. Follow the Shell restart safety checks. No merge, push or release.

## Phase 8 · 15 December 2026

- Built the accepted `modularisation` revisions Lib `2b5269a`, Shell `0a8185091` and Files `d08cee0`. Private mounts excluded unrelated edits and let both Dev builds use the staged installation at its final path. Switched the prefix and both build directories together. The previous prefix and Dev trees are retained under `~/.local/opt/nythera-phase8.MMKw8r9R/rollback/` (4.8 GiB).
- The first Shell restart followed the moved build directory and attempted to load the retired aggregate. Recovered through the approved unrestricted systemd user manager. A second normal `nythera restart` succeeded at the final paths. Checked unlocked state and launcher permissions before restart. Both live processes have `NoNewPrivs: 0`. The transient user units are `nythera-phase8-shell` and `nythera-phase8-files`.
- Verified the Dev launchers, executable and module inodes, 15 pkg-config interfaces and all relocations at the shared prefix. No aggregate remains there. Shell loads nine modules (39 direct dependencies, 118 recursive external libraries). Files loads all 14 (34 and 176). PAM and both Files helpers remain independent of Lib. System helpers were unchanged.
- All 21 focused tests passed in isolated fixtures (6 Lib, 5 Shell, 10 Files). Shell IPC responded and all 48 Nythera layer entries matched across four outputs. Umbriel reported the new Files window. No live authentication, privileged operation or visual acceptance was performed.

### Live memory

Median of five one-second samples per process from `smaps_rollup`, in KiB.

| Application | Aggregate RSS | Aggregate PSS | Aggregate SwapPss | Modular RSS | Modular PSS | Modular SwapPss |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Shell | 93,420 | 73,340 | 385,576 | 275,000 | 206,839 | 0 |
| Files | 42,876 | 29,913 | 54,692 | 272,100 | 206,621 | 0 |

The old processes had run for approximately 74 and 20 hours and were heavily swapped. The new processes were freshly started. Phase 1 recorded only a single Shell PSS of 249,366 KiB. These samples cannot establish an effect on steady-state memory.

Maintainer acceptance remains open for Shell appearance, shortcuts, settings and picker integration, Files theme inheritance, standalone preferences, previews, metadata and helper workflows. Stop before Phase 9. No promotion or publication.

### Phase 8 live follow-up · Files

- Properties now refreshes Metadata availability after asynchronous file information arrives. For Administrator selections, Files verifies user read access and matching device/inode before extraction. The test exercises an initially disabled tab and checks dimensions for a 7 × 3 PNG.
- Private, user-owned rclone mounts reject the root helper. Directory browsing, selection and capacity information, and Properties use the ordinary user route there. The Administrator session stays active for other directories. Mount permissions and privileged mutation policies are unchanged.
- Verified the mount decision for CapsuleCorp, the Pictures symlink, a nested directory and local controls. All 15 focused Files tests passed with isolated fixtures and normal supplementary groups. The build namespace mapped those groups to nobody, which prevented the group-change fixture from passing inside it.
- Rebuilt and launched the Files Dev executable. Verified the mapped window, initial enumeration and 14 installed module inodes. The Properties tab strip now uses shared foreground hover and retains its separate active underline. The maintainer confirmed Metadata and accepted Phase 8.

## Phase 9 · 15 December 2026

- Accepted Phase 8 fixes in Files `9f9a6b9` and live record in Lib `55e7643`. Merged history into Lib `3a6e382`, Files `3017597`, Shell `fe9aae293` and Knowledge Base `main` `e67cbbc`. Retained the testing audit’s suite structure, fixtures and object reuse alongside module-specific dependencies and Shell test identity.
- Files pre-commit validation checked 50 translation units. The merged trees passed 70 Lib, 79 Files, 189 Shell, 90 automation and three Release Please checks. Both applications resolved only the isolated modular installation (Files 14, Shell 9). The Phase 6 isolated Arch build and installation covered the unchanged package recipes. GCC emitted warnings in unchanged Files 7-Zip and Shell Umbriel code.
- [Coordinated release](https://github.com/Nythera-Dev/NytheraLib/actions/runs/49653540240) merged Lib version PR #12 and Files version PR #50. The release trees differ from the tested merges only in version files and Lib’s exact Files coordination pin. Shell AUR publication remains disabled.
- Verified [Lib 0.8.0-1](https://github.com/Nythera-Dev/NytheraLib/actions/runs/49653722027) at `25e841f` (AUR `dbef784`) before [Files 0.4.2-1](https://github.com/Nythera-Dev/Nythera-Files/actions/runs/49653926859) at `33aa527` (AUR `fc3d331`). Both AUR revision markers matched GitHub `testing`. All fourteen split outputs and Files dependency floors of `0.8.0-1` were verified. The release wrapper fast-forwarded both local development branches.
- Existing aggregate users still need manual removal and reinstallation. Files patch notes remain pending because the provider reported depleted credits. Use the existing patch-note recovery workflow once credits are available. No package retry is needed.
