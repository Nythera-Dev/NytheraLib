#!/usr/bin/env python3
"""Orchestrate approved testing snapshots using the existing Arch workflows."""

import argparse
import base64
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import time
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

from handoff import artifact_prefix, tag_name, validate_handoff
from participation import ACTIVE_CONSUMERS, ACTIVE_PROJECTS, CONSUMERS
from plan import REPOSITORIES, SHA, active_aur_state, coordination_pins, git, published

COORDINATION = "packaging/aur/coordination.json"
VERSION_FILES = {"VERSION", ".release-please-manifest.json"}
STABLE_VERSION = r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)"
DEPENDENCY_BOUNDS = {
    "meson.build": re.compile(
        rf"(dependency\('nythera-lib',\s*method: 'pkg-config',\s*version: \[\s*'>={STABLE_VERSION}',\s*'<)({STABLE_VERSION})(?='\s*\])"
    ),
    "packaging/arch/PKGBUILD": re.compile(rf"('nythera-lib<)({STABLE_VERSION})(?=')"),
    "packaging/aur/PKGBUILD": re.compile(rf"('nythera-lib-git<)({STABLE_VERSION})(?=')"),
}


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


def read(project, revision, path, optional=False, *, strip=True):
    try:
        result = api(project, f"contents/{path}?ref={revision}")
    except ValueError as error:
        if optional and isinstance(error.__cause__, HTTPError) and error.__cause__.code == 404:
            return None
        raise
    text = base64.b64decode(result["content"]).decode()
    return text.strip() if strip else text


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


def lib_upper_limit(version):
    major, minor, patch = semver(version)
    return f"{major}.{minor}.{patch + 1}"


def update_dependency_bound(path, contents, upper_limit):
    pattern = DEPENDENCY_BOUNDS[path]
    matches = list(pattern.finditer(contents))
    if len(matches) != 1:
        raise ValueError(f"Expected one NytheraLib upper dependency limit in {path}")
    if semver(matches[0].group(2)) >= semver(upper_limit):
        return contents
    return pattern.sub(lambda match: f"{match.group(1)}{upper_limit}", contents)


def build_dependency_tree(project, revision, upper_limit):
    entries = []
    changed = False
    for path in DEPENDENCY_BOUNDS:
        original = read(project, revision, path, strip=False)
        updated = update_dependency_bound(path, original, upper_limit)
        if updated != original:
            changed = True
            entries.append({"path": path, "mode": "100644", "type": "blob", "content": updated})
    if not changed:
        return None, False
    tree = api(project, "git/trees", "POST", {
        "base_tree": commit(project, revision)["tree"]["sha"],
        "tree": entries,
    })
    return tree["sha"], True


def ensure_consumer_dev_bounds(project, upper_limit):
    dev_tip = tip(project, "dev")
    recipe = read(project, dev_tip, "packaging/aur/PKGBUILD", strip=False)
    bounds = re.findall(r"""['"]nythera-lib-git<([^'"]+)['"]""", recipe)
    if not bounds or all(semver(bound) >= semver(upper_limit) for bound in bounds):
        return dev_tip
    tree, changed = build_dependency_tree(project, dev_tip, upper_limit)
    if not changed:
        return dev_tip
    return create_commit(project, dev_tip, f"chore(deps): set NytheraLib upper limit to <{upper_limit}", tree=tree)


def testing_needs_upper_bound_refresh(project, revision, library, upper_limit):
    if not needs_lib(project, revision, library):
        return False
    pin = read(project, revision, "packaging/aur/lib-revision", optional=True)
    if pin and not ancestor("lib", pin, library):
        return False
    recipe = read(project, revision, "packaging/aur/PKGBUILD")
    version = semver(read("lib", library, "VERSION"))
    constraints = re.findall(r"""['"]nythera-lib-git([<>=]+)([^'"]+)['"]""", recipe)
    has_refreshable_upper = False
    for operator, bound in constraints:
        if operator in (">=", ">"):
            if version < semver(bound):
                return False
        elif operator == "<":
            if semver(bound) < semver(upper_limit):
                has_refreshable_upper = True
        else:
            return False
    return has_refreshable_upper


def refresh_consumer_testing_bounds(project, testing, library, upper_limit):
    ensure_consumer_dev_bounds(project, upper_limit)
    tree, changed = build_dependency_tree(project, testing, upper_limit)
    if not changed:
        return testing
    refresh_sha = api(project, "git/commits", "POST", {
        "message": f"chore(deps): set NytheraLib upper limit to <{upper_limit}",
        "tree": tree,
        "parents": [testing],
    })["sha"]
    dev_tip = tip(project, "dev")
    create_commit(
        project,
        dev_tip,
        f"chore(deps): record NytheraLib <{upper_limit} testing constraint refresh",
        extra_parent=refresh_sha,
    )
    return refresh_sha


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
    return coordination_pins(raw, version or read("lib", revision, "VERSION"))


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
    if inactive := requested - set(ACTIVE_PROJECTS):
        raise ValueError("AUR release participation is disabled for: " + ", ".join(sorted(inactive)))
    library_testing, library_published = state("lib")
    active = coordination(library_published)
    pending = pending_successors(active)
    targets = {project: select(project, pending.get(project), fixed=project in pending)
               for project in ACTIVE_CONSUMERS if project in requested}
    if "lib" in requested:
        targets["lib"] = select("lib")
        library = targets["lib"]["source"]
        lib_pr = targets["lib"]["pr"]
        version = read("lib", lib_pr["head"]["sha"] if lib_pr else library, "VERSION")
        successors = coordination(library, version)
        if library != library_published and pending:
            raise ValueError("Complete the current Lib handoff before advancing Lib: " + ", ".join(pending))
        required = pending_successors(successors)
        if missing := required.keys() - requested:
            raise ValueError("Explicitly authorise the required coordinated successors: " + ", ".join(sorted(missing)))
        for project, pinned in required.items():
            targets[project] = select(project, pinned, fixed=library == library_published)
            targets[project]["coordinated"] = True
    else:
        library = library_published
        successors = {}
        if library_testing != library:
            raise ValueError("Lib testing is ahead of its AUR metadata")
    for project, target in targets.items():
        target["parent"] = history_parent(project, target)
        if project in ACTIVE_CONSUMERS:
            lib_pr = targets.get("lib", {}).get("pr")
            if needs_lib(project, target["source"], lib_pr["head"]["sha"] if lib_pr else library,
                         published_library=True):
                if "lib" not in requested:
                    raise ValueError(f"{project} requires a compatible Lib. Explicitly authorise Lib in this release.")
                raise ValueError(f"{project} requires a Lib revision outside this release")
    if read("lib", library, "packaging/aur/participation.py", optional=True) is None:
        raise ValueError("Lib testing needs the active-project publication workflow. Explicitly authorise an updated Lib.")
    return targets, library, successors


def pending_successors(successors):
    pending = {}
    for project in ACTIVE_CONSUMERS:
        if project not in successors:
            continue
        pinned = successors[project]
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
        upper_limit = lib_upper_limit(read("lib", library, "VERSION"))
        for consumer in CONSUMERS:
            if consumer not in revisions:
                ensure_consumer_dev_bounds(consumer, upper_limit)
        for consumer in ACTIVE_CONSUMERS:
            if consumer in revisions:
                continue
            testing, baseline = state(consumer)
            if baseline is None:
                continue
            if testing != baseline:
                raise ValueError(f"{consumer} testing {testing} is awaiting publication")
            if testing_needs_upper_bound_refresh(consumer, testing, library, upper_limit):
                refresh_sha = refresh_consumer_testing_bounds(consumer, testing, library, upper_limit)
                revisions[consumer] = refresh_sha
                targets[consumer] = {"source": refresh_sha, "testing": testing, "published": baseline, "pr": None, "parent": None}
    consumers = []
    for project in ACTIVE_CONSUMERS:
        if project in revisions:
            if needs_lib(project, revisions[project], library):
                raise ValueError(f"{project} requires a Lib revision outside this release")
            consumers.append({"project": project, "sha": revisions[project]})
    promotions = {project: {"sha": sha, "previous": targets[project]["testing"]}
                  for project, sha in revisions.items()}
    aur = {project: published(project, project) for project in dict.fromkeys(("lib", *promotions))}
    for project, target in targets.items():
        if (aur[project] or {}).get("revision") != target["published"]:
            raise ValueError(f"Published {project} changed during release preparation")
    if "lib" not in promotions and (aur["lib"] or {}).get("revision") != library:
        raise ValueError("Published Lib changed during release preparation")
    return {"validation": {"lib": library, "consumers": consumers, "aur": aur}, "promotions": promotions}


def register_handoff(project, promotion, library, aur, *, retry=False):
    revision = promotion["sha"]
    tag = tag_name(project, revision)
    refs = api("lib", f"git/matching-refs/tags/{tag}")
    ref = next((ref for ref in refs if ref["ref"] == f"refs/tags/{tag}"), None)
    if ref:
        obj = api("lib", f"git/tags/{ref['object']['sha']}")
        record = json.loads(obj["message"])
        tag_sha = ref["object"]["sha"]
        validate_handoff(record, project, revision, promotion["previous"])
        if record["lib"] != library or active_aur_state(record["aur"]) != aur:
            raise ValueError(f"Retained handoff for {project} {revision} has a different Lib or AUR baseline")
    else:
        if retry:
            raise ValueError(f"{project} testing was promoted without a retained validation handoff")
        run = int(os.environ["GITHUB_RUN_ID"])
        prefix = artifact_prefix(project, revision, library)
        artifacts = api("lib", f"actions/runs/{run}/artifacts?per_page=100")["artifacts"]
        matches = [item for item in artifacts if not item["expired"]
                   and re.fullmatch(re.escape(prefix) + r"[1-9][0-9]*", item["name"])]
        if not matches:
            raise ValueError(f"No retained validation artifact for {project} {revision}")
        artifact = max(matches, key=lambda item: int(item["name"].removeprefix(prefix)))
        record = {"project": project, "sha": revision, "previous": promotion["previous"],
                  "lib": library, "aur": aur, "run": run, "artifact": artifact["id"], "digest": artifact["digest"]}
        validate_handoff(record, project, revision, promotion["previous"])
        obj = api("lib", "git/tags", "POST", {
            "tag": tag, "object": os.environ["GITHUB_SHA"], "type": "commit", "message": json.dumps(record, separators=(",", ":")),
            "tagger": {"name": "Nythera release automation", "email": "41898282+github-actions[bot]@users.noreply.github.com",
                       "date": datetime.now(timezone.utc).isoformat()},
        })
        tag_sha = obj["sha"]
        api("lib", "git/refs", "POST", {"ref": f"refs/tags/{tag}", "sha": tag_sha})
    remote_ref = f"refs/tags/{tag}"
    if git("ls-remote", "--refs", f"https://github.com/{REPOSITORIES['lib']}.git", remote_ref) != f"{tag_sha}\t{remote_ref}":
        raise ValueError(f"Retained validation handoff is not visible for {project} {revision}")
    artifact = api("lib", f"actions/artifacts/{record['artifact']}")
    if artifact["expired"] or artifact["digest"] != record["digest"]:
        raise ValueError(f"Retained validation artifact is unavailable for {project} {revision}")
    return record


def publish(project, promotion, library, aur):
    revision, previous = promotion["sha"], promotion["previous"]
    testing, baseline = state(project)
    if testing == baseline == revision:
        return
    if testing not in (previous, revision):
        raise ValueError(f"{project} testing moved during validation")
    if testing != revision and baseline and testing != baseline:
        raise ValueError(f"{project} testing is awaiting publication")
    retry = testing == revision
    register_handoff(project, promotion, library, aur, retry=retry)
    if retry:
        if tip(project, "testing") != revision:
            raise ValueError(f"{project} testing moved before retry")
    else:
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
            retained = publication and any(
                step["name"] == "Restore retained validation outputs" and step["conclusion"] == "success"
                for step in publication.get("steps", ())
            )
            if retained and publication["conclusion"] == "success" and state(project) == (revision, revision):
                print(f"{project} published {revision}: {run['html_url']}", flush=True)
                return
            if not retry:
                raise ValueError(f"{project} publication did not complete: {run['html_url']}")
            api(project, f"{path}/rerun-failed-jobs", "POST")
            retry = False
        time.sleep(20)
    raise ValueError(f"Timed out waiting for {project} publication of {revision}")


def promote(release, project):
    validated_lib = release["validation"]["lib"]
    if project not in ACTIVE_PROJECTS or project not in release["promotions"]:
        return
    promotion = release["promotions"][project]
    if state(project) == (promotion["sha"], promotion["sha"]):
        return
    if project == "lib":
        for consumer in ACTIVE_CONSUMERS:
            selected = release["promotions"].get(consumer)
            if selected and tip(consumer, "testing") != selected["previous"]:
                raise ValueError(f"{consumer} testing changed during Lib validation")
    captured = active_aur_state(release["validation"]["aur"])
    tracked = captured if project == "lib" else {project: captured[project], "lib": captured["lib"]}
    aur = {key: published(key, project) for key in tracked}
    for key, expected in tracked.items():
        if project != "lib" and key == "lib":
            if (aur["lib"] or {}).get("revision") != validated_lib:
                raise ValueError("The validated Lib revision is not the current published Lib")
            if "lib" in release["promotions"]:
                continue  # Lib just published the exact revision retained by this release.
        if aur[key] != expected:
            raise ValueError(f"Published {key} changed during validation")
    publish(project, promotion, validated_lib, aur)


def parse_projects(raw):
    projects = {part.strip().lower() for part in raw.split(",")}
    if not projects or projects - REPOSITORIES.keys():
        raise ValueError("Choose a comma-separated subset of " + ", ".join(ACTIVE_PROJECTS))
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
                consumers = [entry["project"] for entry in release["validation"]["consumers"]]
                print(f"consumers={json.dumps(consumers, separators=(',', ':'))}", file=output)
        else:
            promote(json.loads(os.environ["RELEASE_PLAN"]), args.project)
    except (ValueError, OSError) as error:
        raise SystemExit(str(error)) from error
