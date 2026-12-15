#!/usr/bin/env python3
"""Reuse the validated package from a trusted push to Lib's workflow."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import time
from urllib.error import HTTPError
from urllib.request import Request, urlopen
import zipfile

from participation import ACTIVE_CONSUMERS, CONSUMERS
from plan import MODULES, PACKAGES, REPOSITORIES, module_package

LIB = REPOSITORIES["lib"]
API = os.environ.get("GITHUB_API_URL", "https://api.github.com")


def request(repo, path, authenticated=True):
    headers = {"Accept": "application/vnd.github+json", "X-GitHub-Api-Version": "2022-11-28"}
    req = Request(f"{API}/repos/{repo}{path}", headers=headers)
    if authenticated and (token := os.environ.get("GH_TOKEN")):
        # Do not forward the token to the signed artifact storage URL.
        req.add_unredirected_header("Authorization", f"Bearer {token}")
    try:
        return urlopen(req, timeout=30)
    except HTTPError as error:
        if error.code in (401, 403, 404) and req.has_header("Authorization"):
            return request(repo, path, authenticated=False)
        raise


def query(repo, path):
    with request(repo, path) as response:
        return json.load(response)


def producer_jobs(run_id):
    path = f"/actions/runs/{run_id}/jobs?per_page=100"
    endpoint = f"{API}/repos/{LIB}{path}"
    for delay in (2, 4, 8, 16, None):
        try:
            return query(LIB, path)["jobs"]
        except HTTPError as error:
            if error.code not in (500, 502, 503, 504):
                raise
            error.close()
            if delay is None:
                request_id = error.headers.get("X-GitHub-Request-Id") if error.headers else None
                request_note = f" (GitHub request ID: {request_id})" if request_id else ""
                raise RuntimeError(
                    f"Could not list jobs for {LIB} producer run {run_id} after five attempts. "
                    f"GET {endpoint} returned HTTP {error.code}{request_note}"
                ) from error
            print(
                f"GitHub returned HTTP {error.code} for {LIB} producer run {run_id}; retrying in {delay}s",
                flush=True,
            )
            time.sleep(delay)


def validate_archive(bundle, project, revision=None):
    """Check the complete package collection against its retained metadata."""
    names = bundle.namelist()
    metadata = {f"metadata/{project}/{name}" for name in ("PKGBUILD", ".SRCINFO")}
    if len(names) != len(set(names)) or not metadata <= set(names):
        raise ValueError("Unexpected package archive contents")
    recipe = bundle.read(f"metadata/{project}/PKGBUILD").decode()
    info = bundle.read(f"metadata/{project}/.SRCINFO").decode()
    versions = re.findall(r"^pkgver=(.+)$", recipe, re.M)
    releases = re.findall(r"^pkgrel=(.+)$", recipe, re.M)
    if (len(versions) != 1 or len(releases) != 1
            or not re.fullmatch(r"[A-Za-z0-9_.+]+", versions[0])
            or not re.fullmatch(r"\d+(?:\.\d+)?", releases[0])
            or re.findall(r"^\s*pkgver = (.+)$", info, re.M) != versions
            or re.findall(r"^\s*pkgrel = (.+)$", info, re.M) != releases):
        raise ValueError("Package archive version differs from its metadata")
    if revision:
        comments = re.findall(r"^#\s*nythera-revision:\s*([0-9a-f]{7,40})\s*$", recipe, re.M)
        legacy = re.search(r"\.g([0-9a-f]{12})$", versions[0])
        if (not legacy and comments != [revision]) or (
            legacy and not revision.startswith(legacy.group(1))
        ):
            raise ValueError("Package archive revision differs from the requested revision")
    outputs = re.findall(r"^\s*pkgname = (\S+)$", info, re.M)
    expected = {PACKAGES[project]}
    if project == "lib" and (set(outputs) != expected or ".r" not in versions[0]):
        expected = {module_package(module) for module in MODULES}
    if len(outputs) != len(expected) or set(outputs) != expected:
        raise ValueError("Unexpected package names in archive metadata")
    packages = set(names) - metadata
    expected_files = {
        name: {f"{name}-{versions[0]}-{releases[0]}-{arch}.pkg.tar.zst"
               for arch in ("x86_64", "any")}
        for name in expected
    }
    if len(packages) != len(expected) or any(
        len(packages & candidates) != 1 for candidates in expected_files.values()
    ):
        raise ValueError("Unexpected package files in archive")
    return packages


def download(repo, artifact, key, destination):
    if artifact["expired"] or artifact["name"] != key:
        return False
    try:
        with request(repo, f"/actions/artifacts/{artifact['id']}/zip") as response:
            archive = response.read()
    except HTTPError as error:
        if error.code in (401, 403, 404, 410):
            print("Artifact unavailable. Check retention and cross-repository Actions read access.")
            return False
        raise
    digest = artifact.get("digest")
    if digest and digest != f"sha256:{hashlib.sha256(archive).hexdigest()}":
        raise ValueError("Lib artifact checksum differs from GitHub's recorded digest")
    with zipfile.ZipFile(io.BytesIO(archive)) as bundle:
        validate_archive(bundle, "lib")
        names = set(bundle.namelist())
        for name in names:
            output = destination / name
            output.parent.mkdir(parents=True, exist_ok=True)
            output.write_bytes(bundle.read(name))
    print(f"Reused {key} from {repo}")
    return True


def reuse_consumer_build(key, destination, project="lib"):
    # Allow subsequent runs to reuse a fallback build, including older published
    # Lib revisions that predate the producer workflow. PR artifacts stay local.
    candidates = ACTIVE_CONSUMERS
    if project in CONSUMERS and project not in candidates:
        candidates = (*candidates, project)
    for consumer in candidates:
        repo = REPOSITORIES[consumer]
        results = query(repo, f"/actions/artifacts?name={key}&per_page=100")["artifacts"]
        for artifact in results:
            origin = artifact.get("workflow_run")
            if artifact["expired"] or not origin or origin["head_repository_id"] != origin["repository_id"]:
                continue
            run_id = origin["id"]
            run = query(repo, f"/actions/runs/{run_id}")
            if (run["event"] != "push" or run["head_branch"] not in ("dev", "testing")
                    or run["path"] not in (".github/workflows/aur.yml", ".github/workflows/ci.yml")):
                continue
            jobs = query(repo, f"/actions/runs/{run_id}/jobs?per_page=100")["jobs"]
            if any(job["name"].endswith(" / Acquire NytheraLib") and job["conclusion"] == "success"
                   for job in jobs) and download(repo, artifact, key, destination):
                return


def reuse(revision, key, destination, dev_only=False, project="lib"):
    try:
        runs = query(LIB, f"/actions/workflows/aur.yml/runs?head_sha={revision}&event=push&per_page=100")
    except HTTPError as error:
        if error.code != 404:
            raise
        runs = {"workflow_runs": []}
    branches = ("dev",) if dev_only else ("dev", "testing")
    eligible = [run for run in runs["workflow_runs"] if run["head_branch"] in branches]
    job_name = f"Build NytheraLib ({key.rsplit('-', 1)[-1]})"
    while eligible:
        pending = False
        failed = False
        for run in eligible:
            run_id = run["id"]
            jobs = producer_jobs(run_id)
            builds = [job for job in jobs if job["name"].startswith("Build NytheraLib (")]
            if not builds:
                pending |= query(LIB, f"/actions/runs/{run_id}")["status"] != "completed"
                continue
            build = next((job for job in builds if job["name"] == job_name), None)
            if build is None:
                continue
            if build["status"] != "completed":
                pending = True
                continue
            if build["conclusion"] != "success":
                failed |= build["conclusion"] in ("failure", "timed_out", "action_required")
                continue

            artifacts = query(LIB, f"/actions/runs/{run_id}/artifacts?name={key}")["artifacts"]
            if any(download(LIB, artifact, key, destination) for artifact in artifacts):
                return
        if not pending:
            if failed:
                raise SystemExit("Required NytheraLib validation failed. Fix or re-run the Lib build first.")
            break
        print(f"Waiting for the NytheraLib package job for {revision}", flush=True)
        time.sleep(20)
    reuse_consumer_build(key, destination, project)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("revision")
    parser.add_argument("key")
    parser.add_argument("destination", type=Path)
    parser.add_argument("--dev-only", action="store_true")
    parser.add_argument("--project", choices=REPOSITORIES, default="lib")
    args = parser.parse_args()
    reuse(args.revision, args.key, args.destination, args.dev_only, args.project)
