# NytheraLib Agent Instructions

## Shared Nythera rules

Before editing, check `git status --short` and inspect the owning code and relevant decisions. Keep changes within scope. Read the applicable [engineering standards](../nythera-knowledge-base/standards/engineering.md) and [development workflow](../nythera-knowledge-base/standards/development-workflow.md) in the sibling checkout, or use the [Nythera Knowledge Base](https://github.com/Nythera-Dev/NytheraKnowledgeBase). If a shared runbook is unavailable, the safeguards here still apply. Obtain the runbook before executing a shared procedure that needs it.

- Use `dev` for development. Protect uncommitted work and keep application `main` untouched. Host changes, live configuration or state changes, privileged or shared-prefix installs, launches or restarts, commits, pushes and releases require explicit authorisation. Keep implementation validation off `testing` and AUR.
- Use the existing `build-debug/` (`debugoptimized`) and incremental `just build`. Reserve clean, rebuild, ASan, release builds and full lint or test runs for work that warrants them. Use focused tests and finish with `git diff --check` and a review of the actual diff. After implementation acceptance and before committing, run `just validate-changes`, review its in-place fixes and resolve remaining diagnostics. Use the shared validation skill when available.
- Use disposable fixtures for filesystem and service tests. Before constructing services or filesystem helpers, isolate `HOME`, `NYTHERA_{CONFIG,STATE,DATA}_HOME` and `XDG_{CONFIG,STATE,DATA,CACHE}_HOME`, set `GIO_USE_VFS=local` and disable or privately isolate `DBUS_SESSION_BUS_ADDRESS`. Keep tests off live data and the live session bus. Stop and report any isolation gap or unintended user-data change. Clean up temporary artefacts by exact owned path, including after failures.
- Preserve compatibility with running applications and helpers during coordinated changes. Agree a safe transition before making an incompatible runtime change. Visual and manual acceptance is maintainer-only.
- Maintain owning user documentation when the feature or change is complete and accepted and affects user-facing behaviour. Only the explicit **Publish NytheraDocs** instruction authorises the separate docs-site procedure.
- When a correction recurs or exposes a consequential gap, propose an evidence-based change to the owning instruction, Knowledge Base document or skill. Obtain explicit approval before editing it for that lesson. See [maintainer feedback](../nythera-knowledge-base/context/collaboration.md#maintainer-feedback).

## NytheraLib context and invariants

- **NytheraLib** provides the shared C++23 infrastructure (pkg-config module `nythera-lib`) for **Nythera Shell** and **Nythera Files**, built with **Meson/Ninja** and orchestrated by `just`.
- Development builds install under `$HOME/.local/opt/nythera-lib` with `libdir=lib` (`lib/pkgconfig/nythera-lib.pc`, `include/nythera-lib/**`, `share/nythera-lib/assets/**`). Read `VERSION` and `meson.build` for the current version and SONAME, and the consumer Meson and package declarations for their minimum versions.
- Keep `nythera-lib` application-agnostic: do not add build-time or runtime dependencies on `nythera-shell` or `nythera-files`, hardcode application IDs in shared components, or assume a single application's private asset bundle or configuration ownership.
- Keep application-specific serialization, namespaces and UI semantics in the owning application. Reuse shared helpers and consolidate duplicated infrastructure internally. Preserve public interfaces and ABI where possible.
- Decompose cohesive implementations only when the change demonstrably improves maintainability, correctness, testability or reuse. File size alone does not justify extraction.
- **Shared assets and translations:** NytheraLib is the single source of truth for shared fonts (`assets/fonts/NytheraDisplay-Regular.ttf`, `assets/fonts/nythera-tabler.ttf`), Tabler glyph metadata (`assets/fonts/tabler.json`), and translation keys belonging to shared library components (`assets/translations/*.json`), resolved via `paths::sharedAssetsRoot()` / `paths::sharedAssetPath()`. Do not edit or regenerate non-English translations unless explicitly tasked.
- **Unit tests:** NytheraLib owns its self-contained unit test suite under `tests/`, runnable independently via `just test` without requiring Nythera Shell or Nythera Files.
- Preserve configurable styling primitives, Wayland protocol wrappers (`protocols/`), and development build optimisations (`debugoptimized` default, LLD, split/compressed DWARF, and stdlib assertions in non-release builds). Do not edit or format vendored `third_party/` code or generated protocol headers unless explicitly tasked.

## Lib development and coordination

- For Lib-only work, use the incremental Lib build and focused Lib tests. Installation and consumer rebuilds are unnecessary unless the work requires downstream verification.
- Build Lib before an authorised `just install debug` into the user-local prefix. Build and test consumers against that install. A Lib-only build does not update installed headers, assets or binaries.
- Public headers, class layouts, vtables, inline or template definitions and ABI-affecting settings require rebuilding both consumers after reinstalling Lib. ABI-compatible implementation-only changes need no relink. Running consumers need an authorised restart to map an updated library. Follow the [coordinated rebuild rules](README.md#coordinated-development-and-rebuild-discipline-0x), and the [Shell restart safety check](../nythera-shell/AGENTS.md#nythera-shell-context-and-invariants) for any Shell restart.
- Validate shared assets and translation changes with related tests. For translation keys run `python3 tools/i18n-check.py`. Lib owns `docs/user/` and supporting assets in `docs/assets/`.
- Lib owns the shared [release entry point](../nythera-knowledge-base/subsystems/release.md) and packaging coordination. Preserve compatibility with published consumers and require explicit authorisation for every project being released.
