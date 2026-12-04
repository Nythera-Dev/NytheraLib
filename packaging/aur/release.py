#!/usr/bin/env python3
"""Orchestrate approved testing snapshots using the existing Arch workflows."""

import argparse
import base64
import json
import os
from pathlib import Path
import re
import time
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

from plan import REPOSITORIES, SHA, published

CONSUMERS = ("files", "shell")
COORDINATION = "packaging/aur/coordination.json"
VERSION_FILES = {"VERSION", ".release-please-manifest.json"}


def api(project, endpoint, method="GET", data=None):
    request = Request(
        f"https://api.github.com/repos/{REPOSITORIES[project]}/{endpoint}",
        data=None if data is None else json.dumps(data).encode(),
        headers={
            "Authorization": f"Bearer {os.environ['GH_TOKEN']}",
            "Accept": "application/vnd.github+json",
            "Content-Type": "application/json",
            "X-GitHub-Api-Version": "2026-03-10",
        },
        method=method,
    )
    try:
        with urlopen(request, timeout=30) as response:
            content = response.read()
            return json.loads(content) if content else None
    except HTTPError as error:
        message = json.loads(error.read()).get("message", error.reason)
        raise ValueError(f"{project} {method} {endpoint}: {message}") from error


def read(project, revision, path, optional=False):
    try:
        result = api(project, f"contents/{path}?ref={revision}")
    except ValueError as error:
        if optional and isinstance(error.__cause__, HTTPError) and error.__cause__.code == 404:
            return None
        raise
    return base64.b64decode(result["content"]).decode().strip()


def tip(project, branch):
    return api(project, f"git/ref/heads/{branch}")["object"]["sha"]


def commit(project, revision):
    return api(project, f"git/commits/{revision}")


def ancestor(project, earlier, later):
    return earlier == later or api(project, f"compare/{earlier}...{later}")["status"] == "ahead"


def runs(project, workflow, branch, revision):
    query = urlencode({"branch": branch, "head_sha": revision, "event": "push"})
    return api(project, f"actions/workflows/{workflow}/runs?{query}")["workflow_runs"]


def wait_for_version_pr(project, revision):
    deadline = time.monotonic() + 600
    while time.monotonic() < deadline:
        matches = runs(project, "release-please.yml", "dev", revision)
        if matches and matches[0]["status"] == "completed":
            if matches[0]["conclusion"] != "success":
                raise ValueError(f"{project} version calculation failed: {matches[0]['html_url']}")
            return
        if tip(project, "dev") != revision:
            raise ValueError(f"{project} dev changed while waiting for Release Please")
        time.sleep(10)
    raise ValueError(f"No completed {project} version calculation for {revision}")


def version_pr(project, revision):
    wait_for_version_pr(project, revision)
    owner = REPOSITORIES[project].split("/")[0]
    query = urlencode({"base": "dev", "head": f"{owner}:release-please--branches--dev"})
    candidates = api(project, f"pulls?{query}")
    if not candidates:
        return None
    if len(candidates) != 1:
        raise ValueError(f"Ambiguous Release Please PRs for {project}")
    pr, = candidates
    labels = {label["name"] for label in pr["labels"]}
    paths = {entry["filename"]: entry["status"] for entry in api(project, f"pulls/{pr['number']}/files")}
    if (pr["draft"] or pr["base"]["sha"] != revision
            or pr["head"]["repo"]["full_name"].lower() != REPOSITORIES[project].lower()
            or "autorelease: pending" not in labels
            or paths != dict.fromkeys(VERSION_FILES, "modified")):
        raise ValueError(f"Unexpected Release Please PR for {project}: {pr['html_url']}")
    head = pr["head"]["sha"]
    expected = read(project, head, "VERSION")
    if (semver(expected) <= semver(read(project, revision, "VERSION"))
            or json.loads(read(project, head, ".release-please-manifest.json")) != {".": expected}):
        raise ValueError(f"{project} version PR has inconsistent version files")
    return pr


def semver(version):
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError(f"Unexpected package version {version!r}")
    return tuple(map(int, version.split(".")))


def needs_lib(project, revision, library, *, published_library=False):
    pin = read(project, revision, "packaging/aur/lib-revision", optional=True)
    if pin is not None and not re.fullmatch(SHA, pin):
        raise ValueError(f"{project} lib-revision must contain a full Lib SHA")
    if pin and not ancestor("lib", pin, library):
        return True
    recipe = read(project, revision, "packaging/aur/PKGBUILD")
    version = semver(read("lib", library, "VERSION"))
    for operator, bound in re.findall(r"""['"]nythera-lib-git([<>=]+)([^'"]+)['"]""", recipe):
        # The package carries a .r<count>.g<sha> suffix after VERSION.
        before = version < semver(bound)
        satisfied = {"<": before, "<=": before, "=": False, ">=": not before, ">": not before}
        if operator not in satisfied:
            raise ValueError(f"{project} has an unsupported Lib package constraint: {operator}{bound}")
        if not satisfied[operator]:
            return True
    if published_library and read("lib", library, "packaging/aur/plan.py", optional=True) is None:
        # The first shared-workflow release must precede callers of aur.yml@testing.
        return True
    return False


def coordination(revision, version=None):
    raw = read("lib", revision, COORDINATION, optional=True)
    if raw is None:
        return {}
    config = json.loads(raw)
    if config["version"] != (version or read("lib", revision, "VERSION")):
        return {}
    consumers = config["consumers"]
    if not consumers or any(key not in CONSUMERS or not re.fullmatch(SHA, sha)
                            for key, sha in consumers.items()):
        raise ValueError("coordination.json requires full Files/Shell commit SHAs")
    return consumers


def state(project):
    baseline = published(project, project)
    return tip(project, "testing"), baseline["revision"] if baseline else None


def select(project, pinned=None, *, fixed=False):
    dev = tip(project, "dev")
    testing, baseline = state(project)
    unfinished = baseline is not None and testing != baseline
    source = pinned or (testing if unfinished else dev)
    if pinned and not fixed and not unfinished and pinned != dev and ancestor(project, pinned, dev):
        comparison = api(project, f"compare/{pinned}...{dev}")
        if set(entry["filename"] for entry in comparison["files"]) <= VERSION_FILES:
            # A prior prepare may have merged the version PR before recording
            # final coordination SHAs. Recover the same reviewed source tree.
            source = dev
    if not ancestor(project, source, dev):
        raise ValueError(f"{project} coordination SHA {source} is outside dev history")
    if unfinished and source != testing:
        # Finish a previously approved exact promotion before taking a newer snapshot.
        raise ValueError(f"{project} testing {testing} is awaiting publication")
    return {
        "source": source, "testing": testing, "published": baseline,
        "pr": version_pr(project, source) if not fixed and source == dev and source != testing else None,
    }


def history_parent(project, target):
    testing, source = target["testing"], target["source"]
    if ancestor(project, testing, source):
        return None
    snapshot = commit(project, testing)
    parents = snapshot["parents"]
    if (len(parents) == 2 and ancestor(project, parents[1]["sha"], source)
            and snapshot["tree"] == commit(project, parents[1]["sha"])["tree"]):
        # Older testing snapshots were made with a content-identical promotion merge.
        # Keep that history by adding it as a second parent on dev.
        if tip(project, "dev") == source:
            return testing
    raise ValueError(f"{project} testing cannot fast-forward to {source}")


def resolve(requested):
    library_testing, library_published = state("lib")
    active = coordination(library_published)
    pending = pending_successors(active)
    targets = {project: select(project, pending.get(project), fixed=project in pending)
               for project in CONSUMERS if project in requested}
    if "lib" in requested or any(
        needs_lib(project, target["source"], library_published, published_library=True)
        for project, target in targets.items()
    ):
        targets["lib"] = select("lib")
        library = targets["lib"]["source"]
        lib_pr = targets["lib"]["pr"]
        version = read("lib", lib_pr["head"]["sha"] if lib_pr else library, "VERSION")
        successors = coordination(library, version)
        if library != library_published and pending:
            raise ValueError("Complete the current Lib handoff before advancing Lib: " + ", ".join(pending))
        for project, pinned in pending_successors(successors).items():
            targets[project] = select(project, pinned, fixed=library == library_published)
            targets[project]["coordinated"] = True
    else:
        library = library_published
        successors = {}
        if library_testing != library:
            raise ValueError("Lib testing is ahead of its AUR metadata")
    for project, target in targets.items():
        target["parent"] = history_parent(project, target)
        if project in CONSUMERS:
            lib_pr = targets.get("lib", {}).get("pr")
            if needs_lib(project, target["source"], lib_pr["head"]["sha"] if lib_pr else library,
                         published_library=True):
                raise ValueError(f"{project} requires a Lib revision outside this release")
    return targets, library, successors


def pending_successors(successors):
    pending = {}
    for project, pinned in successors.items():
        _, baseline = state(project)
        if not baseline or not ancestor(project, pinned, baseline):
            pending[project] = pinned
    return pending


def update_ref(project, branch, revision, previous):
    actual = tip(project, branch)
    if actual != previous:
        raise ValueError(f"{project} {branch} changed from {previous} to {actual}")
    if revision != previous:
        api(project, f"git/refs/heads/{branch}", "PATCH", {"sha": revision, "force": False})


def create_commit(project, parent, message, extra_parent=None, tree=None):
    parents = [parent]
    if extra_parent:
        parents.append(extra_parent)
    revision = api(project, "git/commits", "POST", {
        "message": message, "tree": tree or commit(project, parent)["tree"]["sha"], "parents": parents,
    })["sha"]
    update_ref(project, "dev", revision, parent)
    return revision


def checkpoint(project, target):
    source = target["source"]
    if pr := target["pr"]:
        if tip(project, "dev") != source:
            raise ValueError(f"{project} dev moved before merging #{pr['number']}")
        head = pr["head"]["sha"]
        merger = api(project, f"pulls/{pr['number']}/merge", "PUT", {"sha": head, "merge_method": "merge"})
        if not merger["merged"]:
            raise ValueError(f"Could not merge {project} version PR #{pr['number']}: {merger['message']}")
        revision = merger["sha"]
        if [parent["sha"] for parent in commit(project, revision)["parents"]] != [source, head]:
            raise ValueError(f"{project} dev moved while merging the version PR")
        source = revision
    if target["parent"]:
        source = create_commit(project, source, "chore: retain testing promotion history", target["parent"])
    return source


def record_successors(library, successors):
    contents = json.dumps({"version": read("lib", library, "VERSION"), "consumers": successors}, indent=2)
    tree = api("lib", "git/trees", "POST", {
        "base_tree": commit("lib", library)["tree"]["sha"],
        "tree": [{"path": COORDINATION, "mode": "100644", "type": "blob", "content": contents + "\n"}],
    })
    return create_commit("lib", library, "chore: record exact coordinated release revisions", tree=tree["sha"])


def prepare(requested):
    targets, library, successors = resolve(requested)
    print("Release set:", ", ".join(project for project in REPOSITORIES if project in targets), flush=True)
    revisions = {project: checkpoint(project, targets[project]) for project in REPOSITORIES if project in targets}
    if "lib" in targets:
        library = revisions["lib"]
        exact = {project: revisions[project] if targets.get(project, {}).get("coordinated") else pinned
                 for project, pinned in successors.items()}
        if exact != successors:
            library = revisions["lib"] = record_successors(library, exact)
        successors = exact
    consumers = []
    baselines = {}
    for project in CONSUMERS:
        if project in revisions:
            if needs_lib(project, revisions[project], library):
                raise ValueError(f"{project} requires a Lib revision outside this release")
            consumers.append({"project": project, "sha": revisions[project]})
        if "lib" in revisions:
            testing, baseline = state(project)
            if baseline and testing != baseline and targets["lib"]["testing"] != library:
                raise ValueError(f"{project} testing is awaiting publication")
            # Lib's publication also builds its currently published consumer (or
            # dev for a consumer that has yet to publish) unless coordinated.
            fallback = tip(project, "dev") if project not in successors and not baseline else None
            baselines[project] = {"testing": testing, "published": baseline, "fallback": fallback}
            compatibility = {"project": project, "sha": successors.get(project) or baseline or fallback}
            if compatibility not in consumers:
                consumers.append(compatibility)
    promotions = {project: {"sha": sha, "previous": targets[project]["testing"]}
                  for project, sha in revisions.items()}
    return {"validation": {"lib": library, "consumers": consumers}, "promotions": promotions,
            "compatibility_baselines": baselines}


def publish(project, promotion):
    revision, previous = promotion["sha"], promotion["previous"]
    testing, baseline = state(project)
    if testing == baseline == revision:
        return
    if testing not in (previous, revision):
        raise ValueError(f"{project} testing moved during validation")
    if testing != revision and baseline and testing != baseline:
        raise ValueError(f"{project} testing is awaiting publication")
    retry = testing == revision
    update_ref(project, "testing", revision, testing)
    deadline = time.monotonic() + 3 * 3600
    while time.monotonic() < deadline:
        if tip(project, "testing") != revision:
            raise ValueError(f"{project} testing was superseded during publication")
        matches = runs(project, "aur.yml", "testing", revision)
        if matches and matches[0]["status"] == "completed":
            run = matches[0]
            path = f"actions/runs/{run['id']}"
            jobs = api(project, f"{path}/jobs")["jobs"]
            publication = next((job for job in jobs if job["name"].split(" / ")[-1] == "publish"), None)
            if publication and publication["conclusion"] == "success" and state(project) == (revision, revision):
                print(f"{project} published {revision}: {run['html_url']}", flush=True)
                return
            if not retry:
                raise ValueError(f"{project} publication did not complete: {run['html_url']}")
            api(project, f"{path}/rerun", "POST")
            retry = False
        time.sleep(20)
    raise ValueError(f"Timed out waiting for {project} publication of {revision}")


def promote(release, project):
    validated_lib = release["validation"]["lib"]
    if project not in release["promotions"]:
        return
    if project == "lib":
        for consumer, baseline in release["compatibility_baselines"].items():
            if (state(consumer) != (baseline["testing"], baseline["published"])
                    or baseline["fallback"] and tip(consumer, "dev") != baseline["fallback"]):
                # A completed Lib publication can be resumed after one of its
                # consumers has already advanced.
                if state("lib") != (validated_lib, validated_lib):
                    raise ValueError(f"{consumer} changed during Lib validation")
    elif state("lib") != (validated_lib, validated_lib):
        raise ValueError("The validated Lib revision is not the current published Lib")
    publish(project, release["promotions"][project])


def parse_projects(raw):
    projects = {part.strip().lower() for part in raw.split(",")}
    if not projects or projects - REPOSITORIES.keys():
        raise ValueError("Choose a comma-separated subset of lib, files, shell")
    return projects


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=("prepare", "promote"))
    parser.add_argument("--project", choices=REPOSITORIES)
    args = parser.parse_args()
    if args.phase == "promote" and not args.project:
        parser.error("--project is required for promotion")
    try:
        if args.phase == "prepare":
            release = prepare(parse_projects(os.environ["RELEASE_PROJECTS"]))
            with Path(os.environ["GITHUB_OUTPUT"]).open("a") as output:
                print(f"release={json.dumps(release, separators=(',', ':'))}", file=output)
        else:
            promote(json.loads(os.environ["RELEASE_PLAN"]), args.project)
    except (ValueError, OSError) as error:
        raise SystemExit(str(error)) from error
