#!/usr/bin/env python3
"""Run an authorised Nythera release and refresh the released local checkouts."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import subprocess
import sys
import time

from participation import ACTIVE_PROJECTS

REPOSITORY = "Nythera-Dev/NytheraLib"
WORKFLOW = "orchestrate-release.yml"
RUNS_URL = f"https://github.com/{REPOSITORY}/actions/runs"
LIB_DIR = Path(__file__).resolve().parents[2]
DEV_REF = "refs/heads/dev"
GITHUB_DEV_REF = "refs/remotes/github/dev"
FETCH_OPTIONS = ("--no-tags", "--no-prune", "--no-recurse-submodules", "--refmap=")


def project_keys(arguments):
    projects = list(dict.fromkeys(" ".join(arguments).replace(",", " ").split()))
    if not projects:
        raise ValueError("Specify at least one project.")
    unsupported = [project for project in projects if project not in ACTIVE_PROJECTS]
    if unsupported:
        raise ValueError(f"Unsupported projects: {', '.join(unsupported)}. "
                         f"Choose from {', '.join(ACTIVE_PROJECTS)}.")
    return projects


def command(*args, cwd=None):
    result = subprocess.run(args, cwd=cwd, text=True, capture_output=True)
    if result.returncode:
        message = result.stderr.strip() or result.stdout.strip()
        raise ValueError(message or f"{' '.join(args)} exited with status {result.returncode}")
    return result.stdout.strip()


def gh(*args):
    return command("gh", *args, "--repo", REPOSITORY)


def find_run(projects, since):
    for attempt in range(6):
        if attempt:
            time.sleep(2)
        runs = json.loads(gh(
            "run", "list", "--workflow", WORKFLOW, "--branch", "dev",
            "--event", "workflow_dispatch", "--created", f">={since}",
            "--json", "databaseId,displayTitle",
        ))
        matches = [run for run in runs if run["displayTitle"] == f"Release {projects}"]
        if len(matches) == 1:
            return str(matches[0]["databaseId"])
        if matches:
            raise ValueError("Multiple workflow runs match this dispatch.")
    raise ValueError("No workflow run matched this dispatch.")


def dispatch(projects):
    selection = ",".join(projects)
    since = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    output = gh("workflow", "run", WORKFLOW, "--ref", "dev", "-f", f"projects={selection}")
    match = re.search(rf"{re.escape(RUNS_URL)}/([0-9]+)\b", output, re.IGNORECASE)
    if match:
        return match[1]
    try:
        return find_run(selection, since)
    except (OSError, ValueError) as error:
        raise ValueError(f"Release dispatched, but its run could not be identified. {error}\n"
                         f"Check https://github.com/{REPOSITORY}/actions/workflows/{WORKFLOW} "
                         "before dispatching again.") from error


def watch(run_id):
    result = subprocess.run(
        ("gh", "run", "watch", run_id, "--exit-status", "--repo", REPOSITORY)
    )
    if result.returncode:
        try:
            state = json.loads(gh("run", "view", run_id, "--json", "status,conclusion"))
        except (OSError, ValueError) as error:
            raise ValueError(f"Workflow outcome could not be confirmed: {error}") from error
        outcome = state["conclusion"] or state["status"]
        raise ValueError(f"Workflow watch exited with status {result.returncode}. "
                         f"GitHub reports {outcome}.")


def sync_dev(repo):
    def git(*args):
        return command("git", *args, cwd=repo)

    if Path(git("rev-parse", "--show-toplevel")).resolve() != repo.resolve():
        raise ValueError("Expected a Git checkout at this path.")
    previous = git("rev-parse", "--verify", DEV_REF)
    git("fetch", *FETCH_OPTIONS, "github", f"+{DEV_REF}:{GITHUB_DEV_REF}")
    target = git("rev-parse", "--verify", GITHUB_DEV_REF)
    if previous == target:
        print(f"{repo.name}: dev already up to date at {target}")
        return

    try:
        git("merge-base", "--is-ancestor", previous, target)
    except ValueError as error:
        raise ValueError(f"Cannot fast-forward dev from {previous} to {target}. {error}") from error

    if git("rev-parse", "--abbrev-ref", "HEAD") == "dev":
        git("-c", "submodule.recurse=false", "merge", "--ff-only", "--no-autostash", target)
    else:
        # A local fetch enforces fast-forward and refuses to change a branch
        # checked out in another worktree.
        git("fetch", *FETCH_OPTIONS, ".", f"{target}:{DEV_REF}")
    updated = git("rev-parse", "--verify", DEV_REF)
    if updated != target:
        raise ValueError(f"dev is at {updated}, expected {target}.")
    print(f"{repo.name}: dev {previous} -> {updated}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("projects", nargs="+", help=f"Authorised projects ({', '.join(ACTIVE_PROJECTS)})")
    args = parser.parse_args(argv)
    try:
        projects = project_keys(args.projects)
    except ValueError as error:
        parser.error(str(error))

    try:
        run_id = dispatch(projects)
        url = f"{RUNS_URL}/{run_id}"
        print(f"Watching release workflow {url}", flush=True)
        watch(run_id)
    except (OSError, ValueError) as error:
        print(f"Release error: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\nRelease monitoring interrupted. Check the workflow in GitHub Actions.", file=sys.stderr)
        return 130

    print(f"Release succeeded: {url}")
    failed = False
    for project in projects:
        repo = LIB_DIR if project == "lib" else LIB_DIR.parent / f"nythera-{project}"
        try:
            sync_dev(repo)
        except (OSError, ValueError) as error:
            print(f"{repo.name}: dev synchronisation failed: {error}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
