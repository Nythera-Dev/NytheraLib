# Nythera AUR testing packages

The AUR packages `nythera-lib-git`, `nythera-files-git` and `nythera-git` use approved snapshots from their GitHub `testing` branches. Published recipes track `#branch=testing` so Yay and Paru can continue checking for development updates. The recipes are adapted from the checkout builds under `packaging/arch` and target x86_64 Arch Linux and CachyOS.

## Install, update and remove

After the packages have been registered, install both with an AUR helper. For example:

```sh
sudo pacman -Syu --needed base-devel git
yay -S nythera-lib-git nythera-files-git
```

Files pulls in the library if you install Files alone. Use `yay -S nythera-lib-git` for a library-only installation. Paru can be used in place of Yay. If your helper did not track the packages when you originally installed them, run `yay -Y --gendb` or `paru --gendb` once. Use `yay -Syu` or `paru -Syu` to receive published testing versions during a normal system upgrade. Exit and reopen running Nythera apps after updating their library.

Files includes its own artwork, desktop entry, archive backend, image preview support and Polkit helpers. Install the optional packages listed by pacman for features such as network browsing, video/PDF previews and content search. Administrator Mode requires a running Polkit authentication agent in the desktop session. On a previously hand-installed system, follow the [Files installation conventions][files-install] before migrating. The development and packaged helpers use different binary paths and share the same policy filenames.

Remove Files with `sudo pacman -Rns nythera-files-git`. To remove both packages together, run `sudo pacman -Rns nythera-files-git nythera-lib-git`. Keep the library installed while any other packaged consumer requires it.

## Maintainer setup

Deploy validation and orchestration on `dev` in the three repositories. After explicit release authorisation, use the [shared release workflow][release-process]. Include Lib in the authorisation when a consumer needs a newer Lib or the retained-publication workflow on `testing`. The orchestrator confirms Lib publication before promoting the consumer. Application `main` branches stay untouched.

For cross-repository downloads, create a fine-grained GitHub token owned by `Nythera-Dev`. Select NytheraLib, Nythera Files and Nythera Shell under repository access, grant repository **Actions: Read-only**, and complete any organisation approval. In each repository that needs cross-repository downloads, go to **Settings → Secrets and variables → Actions → New repository secret** and save it as `NYTHERA_ARTIFACT_TOKEN`. Files and Shell need the secret to download Lib's artefacts. Lib and Files can use a previously validated fallback artefact from Files. A run can build the exact Lib source itself if a suitable artefact is unavailable.

Enable release PR creation in each repository. If the repository's default Actions token suppresses CI on created PRs, set `RELEASE_PLEASE_TOKEN` to an authorised fine-grained token with Contents and Pull requests write access. Review the required Shell check names when switching to the shared Arch workflow.

After Shell's first AUR release is separately approved, confirm ownership and availability of `nythera-git`. Give the AUR automation account write access or use it to register the new package on its first approved publication. Add its dedicated SSH public key to the AUR account and store the corresponding private key in the Shell repository's `AUR_SSH_PRIVATE_KEY` Actions secret. Verify the AUR host-key fingerprint against the official AUR homepage before storing the known-hosts entry in `AUR_SSH_KNOWN_HOSTS`. The first approved Shell `testing` push can submit the validated recipe to the AUR. See the [AUR submission guidelines][aur-submission].

## Build validation

Pull requests targeting `dev` and pushes to `dev` run development validation. Files and Shell use the shared Lib workflow at `@dev`. Their AUR callers use `@testing` on `testing` pushes. Consumer development builds use Lib's `dev` by default. Set the optional `NYTHERA_LIB_REF` repository variable to a branch, tag or commit SHA when validating coordinated changes. Testing validation and publication use the published baseline regardless of this variable.

Lib builds once and validates Files. Consumer-only runs look for the exact Lib package and build the triggering consumer. The artefact key covers the Lib Git SHA, Arch container digest, weekly Arch package snapshot, architecture and validation scripts. The workflow waits for a matching Lib package job. Failed Lib validation blocks the dependent workflow. Missing, expired or inaccessible artefacts fall back to a fresh build of the same source. A trusted consumer push can supply a previously validated fallback package. A Lib `testing` push can reuse the same snapshot built on `dev`.

Shell development CI uses the shared Arch Lib package for the debug build, tests and clang-tidy. A separate palette-role alpha job checks the Shell and Lib sources. Shell's AUR publication path remains dormant until separately enabled.

### Hosted verification before publication

1. After the validation workflows are deployed to `dev`, use an approved Lib `dev` push to produce the shared package. The reuse search selects eligible push runs. Record the successful producer job's head SHA and full artefact name.
2. Set `NYTHERA_LIB_REF` in Files and Shell to that same Lib SHA or verify Lib's `dev` still points to it. Run CI through a PR targeting `dev` from a branch in the same repository so the Actions token is available. An approved consumer `dev` push also runs CI. Use the same Arch image digest, archive week and validator revision as the producer.
3. In each consumer's **Acquire NytheraLib** log, verify the `Reused … from Nythera-Dev/NytheraLib` line with the exact artefact name from step 1. Ensure **Build and validate Lib if needed** did not compile a fallback. In Shell CI, also verify **Palette role alpha** and the shared Arch debug tests and clang-tidy. These events do not invoke the AUR publish job. Leave `testing` unchanged throughout these checks.

## Versioning and publication

Release Please proposes independent `VERSION` updates on `dev`. Use Conventional Commit messages on `dev` or for squash merges. A `fix:` increments the patch, a `feat:` increments the minor, and a breaking change increments the minor while the version is below 1.0. Documentation alone leaves the version unchanged. The merged version change establishes the next calculation's checkpoint. The automation opens and updates version PRs. Shell retains its separate tag-triggered archive workflow, which needs a separately authorised tag.

Keep the manifest aligned with each project's `VERSION` on `dev`, and keep the bootstrap SHA in its first-parent development history. At the initial rollout the intended Lib `dev` seed is `0.1.1` with the Files #30 work. The deployed Lib and existing AUR snapshot are still `0.1.0`. Include the approved Lib version change when enabling the `0.1.1` seed. The Files and Shell semantic seeds are `0.1.0`. Release Please leaves Files' AI patch notes and scheduled recovery to the existing AUR workflows.

Promote approved snapshots from `dev` to `testing` manually. A `testing` push can publish only its own validated recipe and `.SRCINFO` after package, install and linkage checks pass. The validator redirects the recipe's Git URL to a local `testing` branch at the exact candidate SHA. `makepkg` calculates the existing `VERSION.r<count>.g<hash>` version, resets `pkgrel` to 1 when that version changes and retains it for the same version. The publication job rechecks the `testing` SHA and captured AUR baseline before updating changed metadata.

The published recipe continues to follow `testing`. AUR helpers may see a newly pushed branch commit before the AUR metadata has been updated. Promote only approved snapshots and wait for each publication to complete. A consumer publication validates against the exact Lib revision advertised by the AUR and stops if Lib's `testing` head and published metadata disagree. Re-run it after the Lib metadata is published. Ordinary Lib development and `testing` validation cover Files. Shell runs its own development checks and stays outside Lib and Files CI, compatibility and publication decisions until its first AUR release is approved.

## Coordinated releases

1. Review compatibility with installed binaries as well as source. Rebuilding consumers does not establish ABI compatibility for old installations. Bump Lib's SONAME when the ABI changes and plan a paired upgrade of affected installed packages. A Lib move to `0.2.0` also crosses the current `<0.2.0` bounds. Update the affected Meson, Arch and AUR constraints together. Files #30's `>=0.1.1` requirement already means that release must follow Lib `0.1.1` or a compatible later Lib.
2. When a release needs coordinated successors, add `packaging/aur/coordination.json` to the Lib candidate. Specify Lib's candidate `version` and provide the full SHA of the reviewed Files successor as `consumers.files`. The successor must descend from the published Files revision. Any existing Shell entry is dormant.
3. When a consumer needs a particular Lib change, put the minimum required full Lib commit SHA in its `packaging/aur/lib-revision`. The workflow checks the published Lib's history. Keep the package version and SONAME constraints accurate for users and pacman as well.
4. Prevalidate the whole transition. Promote Lib first and wait for successful AUR publication before touching affected consumers' `testing` branches. Promote the exact consumer SHAs validated with Lib. The consumer's first publication while the plan applies checks for that exact SHA. Once AUR records that SHA or its descendant, later publications can proceed normally. Keep the plan in the Lib snapshot until the affected consumers are published. If a candidate needs correction, revalidate the new successor before promotion. The separate repositories do not have a shared publication transaction, so sequence the promotions and wait for the AUR baseline to settle.

[aur-submission]: https://wiki.archlinux.org/title/AUR_submission_guidelines

[files-install]: https://github.com/Nythera-Dev/Nythera-Files/blob/testing/README.md#installation-conventions-development-packaged-and-unprivileged

[release-process]: https://github.com/Nythera-Dev/NytheraKnowledgeBase/blob/main/subsystems/release.md
