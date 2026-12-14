# NytheraLib modularisation · Phase 1

14 December 2026 · Stop for maintainer review before Phase 2.

All three local `modularisation` branches start from `dev`. Lib started at `d22622e`, Shell at `5952ffc6b` and Files at `d86c1be`. Only Lib needs Phase 1 changes. Existing unrelated working changes remain outside this commit.

## Baseline and outcome

- The architecture decision and dependency analysis already exist. The eleven areas have fourteen Meson ownership groups in [src/meson.build](../src/meson.build). The build still emits the existing aggregate library and standalone checksum archive. The TOML editor stays private. Image and media extraction still share one translation unit.
- Pre-change debug builds on this host (bytes / direct ELF dependencies): Lib 91,332,632 / 40, Shell 98,654,000 / 31, Files 30,293,816 / 21. Shell and Files use `libnythera_lib.so.1`. The PAM, properties and admin helpers have no dynamic dependency on it. One running Shell snapshot measured 249,366 KiB PSS. Files was closed. No applications were launched for timings.
- The incremental before/after comparison includes the same pre-existing local edits. All 229 C++ sources and 318 headers are accounted for once (312 installed source headers, six private). Meson retained 109 targets, 338 installation entries, both pkg-config files and 77 test registrations. The SONAME, direct dependency set and 10,468 defined dynamic symbol names/types match. The same 1,364 Shell and 790 Files undefined names match Lib exports.

- The isolated Phase 1 checkout passed `just build`, all 77 tests, the preview build and `just validate-changes`. The disposable debug installation contained 409 regular files (97,908,114 bytes). Two link probes used its pkg-config modules. The public probe linked Lib and the checksum probe remained independent. No shared-prefix installation or restart.

## Continuation

After review, resume at §12.2 of the modular architecture plan (foundation and application ownership). The current groups describe ownership only. They still share a link target and contain the cross-module dependencies identified in the audit. No module extraction, consumer cutover or package changes have started.
