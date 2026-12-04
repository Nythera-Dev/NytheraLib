#!/usr/bin/env python3
"""Find and restore the immutable validation artifact for a testing promotion."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys
from tempfile import TemporaryFile
from zipfile import ZipFile

from plan import PACKAGES, REPOSITORIES, SHA, git, recipe_hash, verify_recipe
from reuse import LIB, query, request


def tag_name(project, revision):
    return f"aur-validation/{project}/{revision}"


def artifact_prefix(project, revision, library):
    return f"aur-release-{project}-{revision}-{library}-"


def validate_handoff(record, project, revision, previous):
    allowed_state = PACKAGES.keys() if project == "lib" else {project, "lib"}
    aur = record["aur"]
    if (record["project"] != project or record["sha"] != revision or record["previous"] != previous
            or not re.fullmatch(SHA, record["lib"])
            or (project == "lib" and record["lib"] != revision)
            or not {project, "lib"} <= aur.keys() <= allowed_state
            or (project != "lib" and (aur["lib"] or {}).get("revision") != record["lib"])
            or not all(type(record[key]) is int and record[key] > 0 for key in ("artifact", "run"))
            or not re.fullmatch(r"sha256:[0-9a-f]{64}", record["digest"])):
        raise ValueError("Retained validation handoff does not match this testing promotion")


def find(pipeline, project, revision, previous):
    ref = f"refs/tags/{tag_name(project, revision)}"
    if not git("-C", pipeline, "ls-remote", "--refs", "origin", ref):
        return None
    git("-C", pipeline, "fetch", "--depth=1", "--no-tags", "origin", ref)
    tag = git("-C", pipeline, "cat-file", "tag", "FETCH_HEAD")
    record = json.loads(tag.split("\n\n", 1)[1])
    validate_handoff(record, project, revision, previous)
    return record


def restore(record, project, source, destination):
    revision = git("-C", source, "rev-parse", "HEAD")
    validate_handoff(record, project, revision, os.environ["GITHUB_BEFORE"])
    artifact = query(LIB, f"/actions/artifacts/{record['artifact']}")
    origin = artifact["workflow_run"]
    run = query(LIB, f"/actions/runs/{record['run']}")
    prefix = artifact_prefix(project, revision, record["lib"])
    if (artifact["expired"] or artifact["digest"] != record["digest"]
            or not re.fullmatch(re.escape(prefix) + r"[1-9][0-9]*", artifact["name"])
            or origin["id"] != record["run"] or origin["head_repository_id"] != origin["repository_id"]
            or run["event"] != "workflow_dispatch" or run["head_branch"] != "dev"
            or run["path"] != ".github/workflows/orchestrate-release.yml"):
        raise ValueError("Artifact does not match the retained release validation")

    # Download the complete retained archive and verify its digest. Only the
    # metadata is needed by the AUR push and Files patch-note generation.
    with TemporaryFile() as archive:
        with request(LIB, f"/actions/artifacts/{record['artifact']}/zip") as response:
            shutil.copyfileobj(response, archive)
        archive.seek(0)
        if f"sha256:{hashlib.file_digest(archive, 'sha256').hexdigest()}" != record["digest"]:
            raise ValueError("Retained validation artifact checksum differs")
        with ZipFile(archive) as bundle:
            names = bundle.namelist()
            metadata = {f"metadata/{project}/{name}" for name in ("PKGBUILD", ".SRCINFO")}
            package = re.compile(rf"{re.escape(PACKAGES[project])}-[^/]+\.g{revision[:12]}-[^/]+\.pkg\.tar\.zst")
            if len(names) != 3 or not metadata <= set(names) or not package.fullmatch(next(iter(set(names) - metadata), "")):
                raise ValueError("Unexpected retained package or metadata files")
            for name in metadata:
                output = destination / Path(name).relative_to("metadata")
                output.parent.mkdir(parents=True, exist_ok=True)
                output.write_bytes(bundle.read(name))

    recipe = destination / project / "PKGBUILD"
    info = recipe.with_name(".SRCINFO").read_text()
    version = re.findall(r"^pkgver=(.*)$", recipe.read_text(), re.M)
    if len(version) != 1 or re.findall(r"^\s*pkgver = (.*)$", info, re.M) != version:
        raise ValueError("Retained recipe and .SRCINFO versions differ")
    origin = re.escape(f"https://github.com/{REPOSITORIES[project]}.git")
    if not re.search(rf"^\s*source = .*::git\+{origin}#branch=testing$", info, re.M):
        raise ValueError("Retained recipe does not use the testing source")
    verify_recipe(source, recipe_hash(recipe), version[0])


if __name__ == "__main__":
    phase, project = sys.argv[1:]
    if phase == "find":
        record = find("pipeline", project, os.environ["GITHUB_SHA"], os.environ["GITHUB_BEFORE"])
        if record:
            with open(os.environ["GITHUB_OUTPUT"], "a") as output:
                print(f"handoff={json.dumps(record, separators=(',', ':'))}", file=output)
    else:
        restore(json.loads(os.environ["HANDOFF"]), project, Path("source"), Path("metadata"))
