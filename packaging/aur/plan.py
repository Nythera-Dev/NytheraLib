#!/usr/bin/env python3
"""Resolve exact revisions and capture the AUR state a publication depends on."""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from urllib.request import Request, urlopen

from participation import ACTIVE_CONSUMERS, ACTIVE_PROJECTS, CONSUMERS

REPOSITORIES = {
    "lib": "Nythera-Dev/NytheraLib",
    "files": "Nythera-Dev/Nythera-Files",
    "shell": "Nythera-Dev/Nythera-Shell",
}
PACKAGES = {"lib": "nythera-lib-git", "files": "nythera-files-git", "shell": "nythera-git"}
# PACKAGES identifies AUR Git repositories by package base. Lib has no
# installable package named after its base.
MODULES = (
    "core", "config", "filesystem", "network", "discovery", "imaging",
    "metadata-core", "metadata-documents", "metadata-media", "metadata-images",
    "theme", "gui", "widgets", "filedialogs",
)


def module_package(name):
    return f"nythera-lib-{name}-git"


def module_soname(name):
    return f"libnythera_{name.replace('-', '_')}.so"


SHA = r"[0-9a-f]{40}"
LIB_MINIMUM = "nythera-lib-git>="


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def recipe_hash(path):
    text = re.sub(r"^# nythera-revision: [0-9a-f]{40}\n", "", Path(path).read_text(), flags=re.M)
    recipe = re.sub(r"^pkg(?:ver|rel)=.*$", "", text, flags=re.M)
    return hashlib.sha256(recipe.encode()).hexdigest()


def module_minimums(dependencies):
    floors = {}
    for dep in dependencies:
        match = re.fullmatch(r"nythera-lib-([a-z-]+)-git>=(\S+)", dep)
        if match:
            name, bound = match.groups()
            if name in floors or name not in MODULES:
                raise ValueError(f"Unexpected or duplicate Lib dependency: {dep}")
            floors[name] = bound
    if floors and floors.keys() != set(MODULES):
        raise ValueError("Incomplete set of Files module dependencies")
    return floors


def published_outputs(info):
    sections = re.split(r"^pkgname = (\S+)$", info, flags=re.M)
    outputs = sections[1::2]
    # The pre-transition aggregate remains a valid publication baseline.
    if outputs == [PACKAGES["lib"]] or (not outputs and re.search(r"pkgver = .*\.r\d+\.g[0-9a-f]+", info)):
        return outputs
    expected = {module_package(name) for name in MODULES}
    if len(outputs) != len(expected) or set(outputs) != expected:
        raise ValueError("Incomplete or unexpected published Lib outputs")
    if not re.search(r"^pkgbase = nythera-lib-git$", info, re.M):
        raise ValueError("Unexpected Lib package base")
    version = re.search(r"^\s*pkgver = (\S+)$", info, re.M)
    if not version:
        raise ValueError("Missing Lib package version")
    # Collect every provider before checking edges so package order doesn't matter.
    providers = {}
    for package, section in zip(outputs, sections[2::2]):
        identity = f"{package.removesuffix('-git')}={version[1]}"
        module_name = package.removeprefix("nythera-lib-").removesuffix("-git")
        provides = re.findall(r"^\s*provides = (\S+)$", section, re.M)
        abi_provides = [value for value in provides if value.startswith("libnythera_")]
        if (len(provides) != 2 or identity not in provides or len(abi_provides) != 1
                or not re.fullmatch(rf"{re.escape(module_soname(module_name))}=\d+-64", abi_provides[0])):
            raise ValueError(f"Unexpected provides or SONAME for {package}")
        providers[identity] = abi_provides[0]

    for package, section in zip(outputs, sections[2::2]):
        module = package.removesuffix('-git')
        identity = f"{module}={version[1]}"
        deps = re.findall(r"^\s*depends = (\S+)$", section, re.M)
        names = [d for d in deps if d.startswith("nythera-lib")]
        sonames = [d for d in deps if d.startswith("libnythera_")]
        if (identity in names or any(d not in providers for d in names)
                or sorted(sonames) != sorted(providers[d] for d in names)):
            raise ValueError(f"Mismatched module dependencies for {package}")
    return outputs


def published(project, target):
    with tempfile.TemporaryDirectory() as checkout:
        url = f"https://aur.archlinux.org/{PACKAGES[project]}.git"
        git("clone", "--quiet", "--depth=1", url, checkout)
        metadata = Path(checkout, ".SRCINFO")
        if not metadata.exists():
            if project == "shell" and not git("-C", checkout, "rev-list", "--all"):
                return None
            raise ValueError(f"{PACKAGES[project]} has no published .SRCINFO")
        info = metadata.read_text()
        pkgbuild_path = Path(checkout, "PKGBUILD")
        pkgbuild_text = pkgbuild_path.read_text() if pkgbuild_path.exists() else ""
        origin = f"https://github.com/{REPOSITORIES[project]}.git"
        source = re.search(rf"^\s*source = .*::git\+{re.escape(origin)}#branch=testing$", info, re.M)
        pkgrel_field = re.search(r"^\s*pkgrel = (\d+)$", info, re.M)
        pkgrel = int(pkgrel_field.group(1)) if pkgrel_field else 1

        plain_ver = re.search(r"^\s*pkgver = (\d+\.\d+\.\d+)$", info, re.M)
        rev_comment = re.search(r"^#\s*nythera-revision:\s*([0-9a-f]{7,40})\s*$", pkgbuild_text, re.M)
        legacy_ver = re.search(r"^\s*pkgver = ((\d+\.\d+\.\d+)\.r\d+\.g([0-9a-f]{12}))$", info, re.M)

        if plain_ver and rev_comment:
            base_version = plain_ver.group(1)
            version = f"{base_version}-{pkgrel}"
            suffix = rev_comment.group(1)
        elif legacy_ver:
            version, base_version, suffix = legacy_ver.groups()
        else:
            raise ValueError(f"Unexpected published metadata for {PACKAGES[project]}")

        if not source:
            raise ValueError(f"Unexpected published metadata for {PACKAGES[project]}")
        revision = git("ls-remote", "--exit-code", origin, "refs/heads/testing").split()[0]
        if not revision.startswith(suffix):
            if project != target:
                raise ValueError(f"{PACKAGES[project]} testing HEAD differs from its AUR metadata; wait for its publication")
            # The triggering branch may already point at the new candidate.
            headers = {"Accept": "application/vnd.github+json"}
            if token := os.environ.get("GH_TOKEN"):
                headers["Authorization"] = f"Bearer {token}"
            request = Request(
                f"https://api.github.com/repos/{REPOSITORIES[project]}/commits/{suffix}",
                headers=headers,
            )
            with urlopen(request, timeout=30) as response:
                revision = json.load(response)["sha"]
        if not revision.startswith(suffix):
            raise ValueError(f"Published {PACKAGES[project]} source disagrees with pkgver")
        state = {"revision": revision, "version": version, "base_version": base_version, "pkgrel": pkgrel,
                 "aur": git("-C", checkout, "rev-parse", "HEAD"), "recipe": recipe_hash(pkgbuild_path)}
        if project == "lib":
            state["outputs"] = published_outputs(info)
        if project == "files":
            floors = module_minimums(re.findall(r"^\s*depends = (\S+)$", info, re.M))
            if floors:
                state["lib_minimums"] = floors
            minimum = re.search(rf"^\s*depends = {LIB_MINIMUM}(\S+)$", info, re.M)
            if minimum:
                state["lib_minimum"] = minimum.group(1)
        return state


def coordinated_consumers(source):
    config_path = Path(source, "packaging/aur/coordination.json")
    if not config_path.is_file():
        return {}
    return coordination_pins(config_path.read_text(), Path(source, "VERSION").read_text().strip())


def coordination_pins(raw, version):
    config = json.loads(raw)
    if config["version"] != version:
        return {}
    consumers = config["consumers"]
    if not consumers or consumers.keys() - set(CONSUMERS) or any(
        not isinstance(consumers[key], str) or not re.fullmatch(SHA, consumers[key])
        for key in ACTIVE_CONSUMERS if key in consumers
    ):
        raise ValueError("coordination.json requires full commit SHAs for active consumers")
    # Keep dormant entries unchanged when the orchestrator records active successors.
    return consumers


def active_aur_state(state):
    return {project: state[project] for project in ACTIVE_PROJECTS if project in state}


def verify_promotion(source, expected, published_revision):
    if git("-C", source, "rev-parse", "HEAD") == expected:
        return
    if published_revision:
        result = subprocess.run(
            ["git", "-C", source, "merge-base", "--is-ancestor", expected, published_revision],
            check=False,
        )
        if result.returncode == 0:
            return
        if result.returncode != 1:
            result.check_returncode()
    sys.exit(f"Publish the validated consumer commit {expected} before publishing successors")


def plan(project, source, settings, release, library_ref):
    if release and project not in ACTIVE_PROJECTS:
        raise ValueError(f"AUR publication is disabled for {project}")
    refs = {project: git("-C", source, "rev-parse", "HEAD")}
    tracked = ACTIVE_PROJECTS if project == "lib" else (project, "lib")
    state = {key: published(key, project) for key in tracked} if release else {}
    required = ""
    if project == "lib":
        overrides = coordinated_consumers(source)
        for key in ACTIVE_CONSUMERS:
            if key in overrides:
                refs[key] = overrides[key]
            elif state.get(key):
                refs[key] = state[key]["revision"]
            else:
                refs[key] = "dev"
    elif release:
        dependency_pin = Path(source, "packaging/aur/lib-revision")
        refs["lib"] = state["lib"]["revision"]
        if dependency_pin.is_file():
            required = dependency_pin.read_text().strip()
            if not re.fullmatch(SHA, required):
                raise ValueError("lib-revision must contain a full NytheraLib commit SHA")
    else:
        refs["lib"] = library_ref or "dev"

    # Resolve branch refs once. Every build subsequently checks out the recorded SHA.
    for key, ref in refs.items():
        if not re.fullmatch(SHA, ref):
            matches = git("ls-remote", "--exit-code", f"https://github.com/{REPOSITORIES[key]}.git",
                          f"refs/heads/{ref}", f"refs/tags/{ref}", f"refs/tags/{ref}^{{}}")
            revisions = {name: sha for sha, name in map(str.split, matches.splitlines())}
            refs[key] = next(revisions[name] for name in
                             (f"refs/heads/{ref}", f"refs/tags/{ref}^{{}}", f"refs/tags/{ref}")
                             if name in revisions)
    matrix = [{"project": key, "repository": REPOSITORIES[key], "sha": sha,
               "published": (state.get(key) or {}).get("revision", "")}
              for key, sha in refs.items() if key != "lib"]
    write_plan(refs["lib"], required, matrix, state, settings)


def plan_release(raw, settings):
    selection = json.loads(raw)
    library = selection["lib"]
    consumers = selection["consumers"]
    if not re.fullmatch(SHA, library) or any(entry["project"] not in CONSUMERS for entry in consumers):
        raise ValueError("Release validation requires exact Lib and consumer SHAs")
    matrix = [{**entry, "repository": REPOSITORIES[entry["project"]], "published": ""}
              for entry in consumers if entry["project"] in ACTIVE_CONSUMERS]
    if any(not re.fullmatch(SHA, entry["sha"]) for entry in matrix):
        raise ValueError("Release validation requires exact Lib and consumer SHAs")
    state = active_aur_state(selection["aur"])
    for project, expected in state.items():
        if published(project, project) != expected:
            raise ValueError(f"Published {project} changed before validation")
    write_plan(library, "", matrix, state, settings)


def pkgver(version):
    """Extract the source component of a pkgver or pkgver-pkgrel string."""
    return re.sub(r"-[0-9]+$", "", version)


def verify_recipe(source, fingerprint, published_version):
    repo = Path(source)
    if recipe_hash(repo / "packaging/aur/PKGBUILD") != fingerprint:
        sys.exit("The AUR recipe differs from the validated source recipe")
    version = (repo / "VERSION").read_text().strip()
    published_pkgver = pkgver(published_version)
    if published_pkgver == version:
        return
    count = git("-C", source, "rev-list", "--count", "HEAD")
    short_sha = git("-C", source, "rev-parse", "--short=12", "HEAD")
    if f"{version}.r{count}.g{short_sha}" != published_pkgver:
        sys.exit("The checked out source does not match the AUR snapshot version")


def write_plan(library, required, matrix, state, settings):
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        print(f"lib={library}", file=output)
        print(f"required={required}", file=output)
        print(f"has_consumers={str(bool(matrix)).lower()}", file=output)
        print(f"matrix={json.dumps({'include': matrix}, separators=(',', ':'))}", file=output)
        print(f"aur={json.dumps(state, separators=(',', ':'))}", file=output)
        print(f"pipeline={git('-C', settings, 'rev-parse', 'HEAD')}", file=output)


if __name__ == "__main__":
    if sys.argv[1] == "release-validation":
        plan_release(*sys.argv[2:])
    elif sys.argv[1] == "verify":
        state = active_aur_state(json.loads(sys.argv[2]))
        for project, expected in state.items():
            if published(project, sys.argv[3]) != expected:
                sys.exit(f"Published {project} changed during validation. Re-run against the new AUR state.")
    elif sys.argv[1] == "successor":
        project = sys.argv[3]
        print(coordinated_consumers(sys.argv[2]).get(project, "") if project in ACTIVE_CONSUMERS else "")
    elif sys.argv[1] == "promotion":
        verify_promotion(*sys.argv[2:])
    elif sys.argv[1] == "recipe":
        verify_recipe(*sys.argv[2:])
    else:
        _, project, source, settings, release, library_ref = sys.argv
        plan(project, source, settings, release == "true", library_ref)
