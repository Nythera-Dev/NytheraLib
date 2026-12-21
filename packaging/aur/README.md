# Nythera AUR testing packages

The `nythera-lib-git` recipe builds one package containing all fourteen shared libraries, their SONAME providers, public headers and pkg-config interfaces, shared assets and the static checksum helper. Applications declare one package minimum and the SONAMEs they use. Each executable still loads only its linked modules and their prerequisites.

## Install, update and remove

After the coordinated publication, install `nythera-files-git` with an AUR helper or select `nythera-lib-git` for the library alone. Pacman installs the full external dependency set in either case.

### Retiring the split outputs

The fourteen old names are outputs of the **same** [AUR package base](https://aur.archlinux.org/pkgbase/nythera-lib-git). Keep that base and its Git history. The new `.SRCINFO` replaces its package list with one `pkgname = nythera-lib-git`. No separate AUR deletion requests, transitional provides or automatic replacements are needed.

1. For the first release, request Lib and Files together. The orchestrator records the reviewed Files successor in Lib even if the previous coordination pin was already satisfied. Check that the generated Lib metadata has one output and all fourteen SONAME providers. Check that Files requires the new output and all fourteen SONAMEs.
2. Once both releases are authorised, publish Lib first. Verify the AUR package base lists only `nythera-lib-git` and the new revision. Check the old `nythera-lib-<module>-git` names for core, config, filesystem, network, discovery, imaging, metadata-core, metadata-documents, metadata-media, metadata-images, theme, gui, widgets and filedialogs have left the index. Allow for index refresh.
3. Publish the coordinated Files revision and verify its AUR dependency list. The previous Files recipe requires the retired outputs, so a fresh Files install can fail between publications.

Existing split installations require manual removal of dependent applications and split packages before reinstalling. Close affected applications first and keep dependency checks enabled.

Files includes its own artwork, desktop entry, archive backend, image preview support and Polkit helpers. Install the optional packages listed by pacman for features such as network browsing, video/PDF previews and content search. Administrator Mode requires a running Polkit authentication agent in the desktop session. On a previously hand-installed system, follow the [Files installation conventions][files-install] before migrating. The development and packaged helpers use different binary paths and share the same policy filenames.

Remove Files with `sudo pacman -Rns nythera-files-git`. Keep NytheraLib while other consumers require it.

## Lightweight AUR metadata publication

Clang with libstdc++ is the supported toolchain for NytheraLib and Nythera Files. Their Arch and AUR recipes select Clang and LLD and declare both as build dependencies. The packages retain the existing C++ runtime dependencies and distribution LTO settings. Lib's installed checksum archive is compiled with `-fno-lto` so it contains native object code.

The `dev → testing` release path generates and validates `PKGBUILD` and `.SRCINFO` directly in GitHub Actions without compiling NytheraLib or Nythera Files in CI or requiring CI build artefacts. AUR packages (`nythera-lib-git`, `nythera-files-git`) remain source-built from `#branch=testing`, and users update via `paru` or `yay` as before.

- For routine releases, `metadata.py` pins `pkgver` to the repository `VERSION`, computes `pkgrel` (`1` for a new `VERSION`, `pkgrel + 1` for a new revision at the same `VERSION`, unchanged on a retry of the same revision), embeds `# nythera-revision: <40-char-sha>` in `PKGBUILD`, and validates `.SRCINFO`.
- For changes affecting the package recipe, dependencies, installed files or Lib compatibility, run one targeted package build/install check on Theraxis before promoting to `testing` rather than running mandatory CI builds on every release.

## Maintainer setup

Deploy the lightweight workflows and `packaging/aur/metadata.py` on `dev` in NytheraLib and Nythera Files. Application `main` branches stay untouched.

Enable release PR creation in each repository. If the repository's default Actions token suppresses CI on created PRs, set `RELEASE_PLEASE_TOKEN` to an authorised fine-grained token with Contents and Pull requests write access. Each repository that publishes to AUR needs `AUR_SSH_PRIVATE_KEY` configured.

Shell's AUR publication remains disabled until separately approved.

## Run an authorised release

Use the standard local release command from either checkout once the maintainer has explicitly authorised the requested projects.

```sh
just release files
just release lib
just release lib files
```

Comma-separated inputs such as `just release lib,files` also work. Use an authenticated GitHub CLI. Files locates Lib at `../nythera-lib` by default and accepts a `NYTHERA_LIB_DIR` override. The command uses the Lib checkout and resolves the Files checkout as `nythera-files` beside it.

The command dispatches the [shared release workflow][release-process] on Lib's `dev`, prints the run URL and watches that run through publication. Include Lib in the authorisation when a consumer needs a newer Lib or coordinated release. The orchestrator confirms Lib publication before promoting the consumer.

After workflow success, the command fetches `github/dev` and fast-forwards each released local `dev` branch. From another branch or detached HEAD it advances only the `dev` ref. The command reports each branch's previous and updated SHA or that it is already up to date. A failed or cancelled workflow skips local sync. Sync failures are reported per checkout and return an error even after successful publication. GitGud catches up on the next ordinary push.

## Versioning and publication

Release Please proposes independent `VERSION` updates on `dev`. Use Conventional Commit messages on `dev` or for squash merges. A `fix:` increments the patch, a `feat:` increments the minor, and a breaking change increments the minor while the version is below 1.0. Documentation alone leaves the version unchanged. The merged version change establishes the next calculation's checkpoint.

Promote approved snapshots from `dev` to `testing` through `orchestrate-release.yml`. A `testing` push runs unit tests, generates and validates `PKGBUILD` and `.SRCINFO` in `VERSION-pkgrel` format without `pkgver()`, and publishes changed metadata to the AUR. Files' changelog job reads `pkgver` and `pkgrel` from the `aur-metadata` artefact to publish `VERSION-pkgrel` patch notes.

The published recipe continues to follow `#branch=testing`. Consumers declare only minimum-version and per-module SONAME dependencies on NytheraLib, with no upper-version dependency limits. Shell runs its own development checks and stays outside Lib and Files compatibility and publication decisions until its first AUR release is approved.

## Coordinated releases

1. Review compatibility with installed binaries as well as source. Rebuilding consumers does not establish ABI compatibility for old installations. When a module’s ABI changes, bump its `soversion` in `src/meson.build` and update that module’s SONAME provider and matching dependencies in both recipes. Regenerate `.SRCINFO` and plan a paired upgrade of affected installed packages. Review minimum versions and SONAME dependencies as part of the coordinated change.
2. When a release needs coordinated successors, add `packaging/aur/coordination.json` to the Lib candidate. Specify Lib's candidate `version` and provide the full SHA of the reviewed Files successor as `consumers.files`. The successor must descend from the published Files revision. Any existing Shell entry is dormant.
3. When a consumer needs a particular Lib change, put the minimum required full Lib commit SHA in its `packaging/aur/lib-revision`. The workflow checks the published Lib's history. Keep the package version and SONAME constraints accurate for users and pacman as well.
4. Prevalidate the whole transition. Promote Lib first and wait for successful AUR publication before touching affected consumers' `testing` branches. Promote the exact consumer SHAs validated with Lib. The consumer's first publication while the plan applies checks for that exact SHA. Once AUR records that SHA or its descendant, later publications can proceed normally. Keep the plan in the Lib snapshot until the affected consumers are published. If a candidate needs correction, revalidate the new successor before promotion. The separate repositories do not have a shared publication transaction, so sequence the promotions and wait for the AUR baseline to settle.

[aur-submission]: https://wiki.archlinux.org/title/AUR_submission_guidelines

[files-install]: https://github.com/Nythera-Dev/Nythera-Files/blob/testing/README.md#installation-conventions-development-packaged-and-unprivileged

[release-process]: https://github.com/Nythera-Dev/NytheraKnowledgeBase/blob/main/shared/release.md
