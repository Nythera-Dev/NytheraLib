# NytheraLib Agent Instructions

Repository-specific guidance supplementing global agent instructions. Follow global rules alongside this document; do not treat this file as replacing them.

See the [Nythera Knowledge Base](https://github.com/Nythera-Dev/NytheraKnowledgeBase) for shared decisions and context. This file remains authoritative for this repository’s agent workflow.

## Engineering philosophy

Keep Nythera lightweight, responsive, reliable and maintainable. Prefer proven approaches and practical fallbacks to unnecessary complexity. Judge safeguards against realistic risks and their costs to performance, compatibility, usability and maintenance; benchmark potentially expensive ones. Respect accepted risks and do not expand agreed safeguards without approval.

## Common development rules

### Workflow, scope and tool efficiency

- **Orient and inspect:** Check `git status --short` before edits. Identify the owning subsystem with `rg --files`, focused `rg -n` searches, and bounded `sed -n` reads. Exclude `third_party/`, build trees, generated output, caches, and unrelated large assets unless relevant.
- **Implement coherently:** Keep related edits together. Avoid touching unrelated code, speculative abstractions, unnecessary refactoring, or mass reformatting. For research-only requests, inspect and explain without editing.
- **Preserve behaviour and invariants:** Preserve dark sci-fi/fantasy aesthetics, configurable styling, Umbriel compatibility, and approved architectural decisions. Surface conflicts with documented technical invariants rather than silently bypassing them.
- **Tool efficiency:** Prefer repository source over external browsing; prefer direct Git, `rg`/`sed`, and focused patches over heavy scripts (use Python or shell only for structured processing or reproducible diagnostics). Keep compiler/test output in local logs and inspect excerpts rather than dumping full logs. Await completion without repeated polling; check exit codes. Do not use subagents for routine work; delegate only independent bounded work where coordination costs are justified. Reuse existing visual captures for unchanged visual states.

### Build, formatting and validation safeguards

- Use the existing `build-debug/` directory (`debugoptimized` default) and incremental `just build` (which configures if necessary; do not run `just configure` before every build).
- Do not run `just rebuild`, `just clean`, ASan, release builds, full `just lint`, or full `just test` by default.
- After an implementation has been accepted and before committing, run `just validate-changes`. It applies available Clang fixes to the changed C/C++ files and affected translation units, runs ShellCheck on changed shell scripts, and checks diff hygiene. Resolve any remaining diagnostics before committing and stage the resulting fixes. Use the existing development build metadata for C/C++ checks and continue to run implementation-appropriate targeted builds and tests.
- Before a targeted Meson test, use `meson test -C build-debug --list` once if the exact test name is unknown, then run `meson test -C build-debug <test-name> --print-errorlogs`. Add a focused isolated regression test when protecting a deterministic contract not already covered; do not invent arbitrary tests merely to tick a box.
- **Review before finishing:** Run `git diff --check`, review the changed-file list and focused diff, check affected architectural invariants, and report actual checks run, scope, and unresolved items. Never cite unverified claims or inferred test passes.

- **Runtime compatibility during coordinated changes:** Before changing shared assets, resource layouts, public library interfaces or other files consumed at runtime, account for currently running applications and any subprocesses/helpers they may launch. Preserve compatibility with the active runtime until the coordinated build, installation and authorised restart are complete. If compatibility cannot be maintained, stop before the incompatible change and agree a safe transition and recovery plan with the maintainer. Validate affected runtime paths, including security-critical helpers where relevant, before removing temporary compatibility measures. Never weaken authentication or other safety checks to conceal a deployment mismatch.

- **Shell restart safety (NoNewPrivs):** Before any authorised live Nythera Shell restart, including coordinated downstream restarts, check `NoNewPrivs` in `/proc/<pid>/status` for the actual launching process/environment. Never launch or restart live Shell from an environment with `NoNewPrivs: 1`; this restriction is inherited and cannot be cleared by exec or disown. If the launch environment is restricted or cannot be verified, leave the restart to the maintainer from an unrestricted terminal or use an explicitly authorised, verified unrestricted launch mechanism. After restarting, verify `NoNewPrivs: 0` in `/proc/<nythera-pid>/status` for the actual running Shell before declaring deployment successful or asking the maintainer to test locking. Do not change PAM or authentication permissions to work around this deployment problem.

### Authorisation and Git safety

- Do not modify live user configuration (`~/.config/nythera`, `~/.local/state/nythera`), install host packages, modify system configuration, write to system prefixes (`/usr`, `/usr/local`), restart running applications/services, commit, or push without explicit authorisation.
- Protect uncommitted work: do not reset, overwrite, stash, rebase, force-push, or merge into `main` without explicit approval and an accounted-for state.
- Use `dev` as the development target. Use a dedicated branch based on `dev` for issue-backed changes; for other work, create a temporary task branch or worktree when appropriate for substantial or risky changes.
- When authorised to commit or push "your changes", identify and stage the complete relevant session change set across implementation, tests, assets, and docs (never blindly staging the entire working tree; ask if ownership is uncertain). Verify the remote branch after pushing and report what was committed, what was pushed, and any relevant uncommitted files.

#### Publishing `dev`

- GitHub (`github`) is the canonical development remote. GitGud (`gitgud`) is the publishing mirror. Keep one push destination per remote.
- For issue-backed work, follow the shared [issue-backed development workflow](https://github.com/Nythera-Dev/NytheraKnowledgeBase/blob/main/standards/development-workflow.md#issue-backed-development-workflow). After acceptance and publication authorisation, commit to the task branch, push it to GitHub, open a PR targeting `dev` with a non-closing issue reference, describe changes and validation (including root cause and relevant source files for bug fixes), and complete the merge. Synchronise local `dev` with GitHub, push `dev` to GitGud and verify both remote heads. The maintainer closes the issue when ready. No additional mandatory PR review or CI gate is introduced.
- For work without an associated issue, when authorised to publish, run commands individually rather than chaining them:
  1. Commit the approved changes to `dev`.
  2. Run `git push github dev`.
  3. Run `git push gitgud dev`.
  4. Verify both remote `dev` branches match local `dev`.
- If a push fails, investigate the failure before retrying. Preserve history and use the same commit on both remotes; never force-push without explicit authorisation.
- Use Conventional Commits for development changes: `fix` produces a patch increment, `feat` a minor increment, breaking changes a minor increment while pre-1.0, and documentation-only changes no increment. Release Please manages independent version checkpoints through PRs targeting `dev`; do not manually bump versions for routine releases.

#### CI/CD and release authorisation

- Follow the shared [release process in the Nythera Knowledge Base](https://github.com/Nythera-Dev/NytheraKnowledgeBase/blob/main/subsystems/release.md). `dev` is the ordinary development branch. Pushing to `dev` does not automatically run heavyweight GitHub builds; Release Please still maintains version PRs there. AUR publication targets `testing`. Leave application `main` untouched.
- A maintainer's explicit instruction to release one or more projects authorises the release. Normal development publication and manual acceptance are separate.
- After authorisation and once the entry point is deployed, dispatch `orchestrate-release.yml` on NytheraLib's `dev` using `gh workflow run orchestrate-release.yml -R Nythera-Dev/NytheraLib --ref dev -f projects=files`. Supply the authorised project keys as a comma-separated subset of `lib` and `files`. Follow the resulting run through publication.
- Lib and Files are the active participants in shared validation and AUR publication. Shell retains its own development CI. Keep Shell out of Lib and Files validation, artifact lookup and release coordination until its first AUR release is separately approved.
- The workflow validates and promotes only explicitly authorised projects. If a dependency or pending coordinated successor also needs a release, obtain explicit authorisation for it before proceeding. The workflow merges applicable Release Please PRs and validates the exact revisions before promoting to `testing`. Dependent consumer promotions wait for confirmed Lib publication.
- Orchestrated `testing` pushes publish from the retained validation artefacts. Retry failed orchestration jobs to reuse the same artefacts. Ordinary `testing` pushes continue through the full shared validation path.
- The release guide tracks deployment of the retained-publication workflow and verification through a separately authorised release.
- Implementation validation must leave `testing` and AUR untouched. Report local checks, hosted CI and actual release verification separately.

### Baseline test isolation and data safety

- All tests involving filesystem mutations or user/system services must operate exclusively on isolated, disposable fixtures—never touching live user config, home directory contents, or the live session bus.
- Any test constructing `ConfigService` or service/filesystem helpers must isolate `HOME`, `NYTHERA_{CONFIG,STATE,DATA}_HOME`, `XDG_{CONFIG,STATE,DATA,CACHE}_HOME`, set `GIO_USE_VFS=local`, and disable or privately isolate `DBUS_SESSION_BUS_ADDRESS` before instantiation; never fall back silently to the live session bus.
- Create fixture roots exclusively (`mkdtemp` or exclusive `create_directory`) and clean up by exact owned path only—never via prefix or wildcard sweeps.
- **Mandatory temporary artefact cleanup:** Before finishing any task, remove all temporary build trees, worktrees, test fixtures, profiling artefacts, logs, screenshots and disposable environments created solely for that task, including those from failed or interrupted attempts. Track exact owned paths as they are created. Retain only explicitly requested artefacts or those necessary for review, diagnostics or rollback; report retained paths and reasons, and any cleanup failures. Never remove pre-existing files, user data, active build/install directories or unrelated work. Verify cleanup before reporting completion.
- Drain asynchronous workers and helper sessions cleanly before teardown; avoid `std::exit()` or unguarded paths that skip fixture disposal. Immediately stop and report any unintended user-data modification or isolation gap.

---

## NytheraLib context and invariants

- **NytheraLib** provides the shared C++23 infrastructure (`libnythera_lib.so.0.1.0`, `SONAME: libnythera_lib.so.0`, pkg-config module `nythera-lib`) for **Nythera Shell** and **Nythera Files**, built with **Meson/Ninja** and orchestrated by `just`.
- Development builds install under `$HOME/.local/opt/nythera-lib` with `libdir=lib` (`lib/pkgconfig/nythera-lib.pc`, `include/nythera-lib/**`, `share/nythera-lib/assets/**`). Files requires `nythera-lib` at `>=0.1.1, <0.2.0`; Shell requires `>=0.1.0, <0.2.0`.
- Keep `nythera-lib` application-agnostic: do not add build-time or runtime dependencies on `nythera-shell` or `nythera-files`, hardcode application IDs in shared components, or assume a single application's private asset bundle or configuration ownership.
- Keep application-specific serialization, namespaces and UI semantics in the owning application. Reuse shared helpers and consolidate duplicated infrastructure internally. Preserve public interfaces and ABI where possible.
- Decompose cohesive implementations only when the change demonstrably improves maintainability, correctness, testability or reuse. File size alone does not justify extraction.
- **Shared assets and translations:** NytheraLib is the single source of truth for shared fonts (`assets/fonts/NytheraDisplay-Regular.ttf`, `assets/fonts/nythera-tabler.ttf`), Tabler glyph metadata (`assets/fonts/tabler.json`), and translation keys belonging to shared library components (`assets/translations/*.json`), resolved via `paths::sharedAssetsRoot()` / `paths::sharedAssetPath()`. Do not edit or regenerate non-English translations unless explicitly tasked.
- **Unit tests:** NytheraLib owns its self-contained unit test suite under `tests/`, runnable independently via `just test` without requiring Nythera Shell or Nythera Files.
- Preserve configurable styling primitives, Wayland protocol wrappers (`protocols/`), and development build optimisations (`debugoptimized` default, LLD, split/compressed DWARF, and stdlib assertions in non-release builds). Do not edit or format vendored `third_party/` code or generated protocol headers unless explicitly tasked.

## Cross-repository coordination (`0.1.x`)

- **Downstream consumers:** `nythera-shell` and `nythera-files` dynamically link `libnythera_lib.so.0` and include installed headers from `include/nythera-lib/`.
- **Lib-only work:** Run incremental `just build` and the applicable targeted Lib tests. A Lib-only check does not require installing the library or rebuilding either app. Visual and manual acceptance, including standalone previews, is maintainer-only.
- **Build and install order for coordinated app work:** Run `just build` in Lib, then `just install debug` when authorised to update the user-local dev prefix. Do this before building or testing Shell or Files against the changed library. Without the prefix update, do not report downstream builds or tests as verifying the changed Lib.
- **Implementation-only (`.cpp`) changes** preserving binary compatibility only require rebuilding and reinstalling `nythera-lib`; running consumer processes must be restarted (only when explicitly authorised) to map the updated shared library.
- **Public header (`.h`), layout, vtable, inline/template, or ABI-affecting option changes** (such as `debug`/`debugoptimized` vs `release`, sanitizers, or C++ toolchain/stdlib upgrades) require rebuilding and reinstalling `nythera-lib` and then rebuilding **both** `nythera-shell` and `nythera-files`. See `README.md` for full details.

## Choose validation by change type

| Change                                                                           | Default validation                                                                                                                                         |
| -------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Documentation or comments only                                                   | `git diff --check`. No C++ build/tests.                                                                                                                    |
| Implementation-only (`.cpp`) changes preserving binary compatibility             | Incremental `just build`; run directly affected library tests with `meson test -C build-debug <test-name> --print-errorlogs`.                                |
| Unit tests, shared assets, or translation key changes                            | For translation edits, run `python3 tools/i18n-check.py`; run targeted `meson test -C build-debug <test-name> --print-errorlogs` (never edit non-English translations unless tasked). |
| Public headers (`.h`), inline/template code, `meson.build`, or ABI-affecting opts | Incremental `just build`, directly affected library tests, and (when authorised to install) `just install debug` followed by rebuilding/testing affected consumers. |

## Working with project documentation

- `README.md`: development build/install/test workflow (`justfile`), user-local prefix (`$HOME/.local/opt/nythera-lib`), shared assets, and coordinated `0.1.x` rebuild discipline.
- `meson.build` and `meson_options.txt`: installed public headers, shared `assets/` install rules, `nythera-lib.pc` generation, `native_optimizations`, `system_libraries`, and `tests` options.
- `tools/i18n-check.py`: shared library translation key validation against `assets/translations/en.json`.

### User-facing documentation ownership

- `nythera-lib` owns its user-facing documentation in `docs/user/` and supporting assets in `docs/assets/`.
- `nythera-shell` owns its `docs/user/`, `docs/assets/` and `docs/plugin-api.json`; `nythera-files` owns its `docs/user/` and `docs/assets/`.
- [NytheraDocs](https://github.com/Nythera-Dev/NytheraDocs) synchronises and publishes this content as a unified MkDocs website. [NytheraKnowledgeBase](https://github.com/Nythera-Dev/NytheraKnowledgeBase) retains architectural decisions, rationale and development workflows.

### Automatic documentation maintenance

- Incremental commits and pushes during active development do not trigger documentation updates.
- When a feature is complete and accepted, or when an accepted change or bug fix alters existing documented behaviour, update the relevant user documentation in `docs/user/` (and `docs/assets/` where applicable) to describe the finished behaviour, verified against library source.
- Do not document incomplete features as available, and do not use user documentation to record development progress, temporary implementation states or ongoing work.
- If a completed change does not affect user-facing documentation, no documentation update is necessary.
- Documentation maintenance is triggered by completion and acceptance, **not** by individual commits or pushes. Preserve existing Git authorisation requirements.

### Explicit publishing command: Publish NytheraDocs

When the maintainer gives the instruction **Publish NytheraDocs**:

1. Use the existing NytheraDocs synchronisation tooling (`tools/sync-docs.sh`) to synchronise Shell, Files and Lib documentation from their owning repositories.
2. Preserve unrelated changes in all repositories.
3. Validate the synchronised content, navigation and assets.
4. Run the existing strict MkDocs build.
5. Commit and push the resulting NytheraDocs changes to `main`.
6. Report what was synchronised, validation results and any outstanding issues.

This instruction explicitly authorises the documentation publishing operation only. It does not authorise application releases, AUR publication, application code changes or unrelated commits. Do not automatically publish NytheraDocs following ordinary development commits or pushes.
