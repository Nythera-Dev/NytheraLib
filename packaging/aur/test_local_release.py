from contextlib import redirect_stderr, redirect_stdout
import io
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import call, patch

import local_release as release


class WorkflowTests(unittest.TestCase):
    def setUp(self):
        self.stdout = io.StringIO()
        self.stderr = io.StringIO()
        self.enterContext(redirect_stdout(self.stdout))
        self.enterContext(redirect_stderr(self.stderr))

    def test_selection_deduplicates_in_first_seen_order(self):
        self.assertEqual(release.project_keys(["files, lib", "files", "lib"]), ["files", "lib"])

    def test_invalid_selection_never_dispatches(self):
        with patch.object(release, "dispatch") as dispatch:
            for arguments in ([], [","], ["lib", "shell"]):
                with self.subTest(arguments=arguments), self.assertRaises(SystemExit) as error:
                    release.main(arguments)
                self.assertEqual(error.exception.code, 2)
        dispatch.assert_not_called()

    def test_direct_dispatch_watches_exact_run_and_syncs_only_files(self):
        url = f"{release.RUNS_URL}/42"
        with (
            patch.object(release, "gh", return_value=url) as gh,
            patch.object(release.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as run,
            patch.object(release, "sync_dev") as sync,
        ):
            self.assertEqual(release.main(["files"]), 0)
        gh.assert_called_once_with("workflow", "run", release.WORKFLOW, "--ref", "dev", "-f", "projects=files")
        run.assert_called_once_with(("gh", "run", "watch", "42", "--exit-status", "--repo", release.REPOSITORY))
        sync.assert_called_once_with(release.LIB_DIR.parent / "nythera-files")
        self.assertIn(f"Release succeeded: {url}", self.stdout.getvalue())

    def test_pending_fallback_retries_and_filters_by_project_input(self):
        other = {"databaseId": 1, "displayTitle": "Release files"}
        wanted = {"databaseId": 2, "displayTitle": "Release lib,files"}
        with (
            patch.object(release, "gh", side_effect=["", json.dumps([other]), json.dumps([other, wanted])]) as gh,
            patch.object(release.time, "sleep"),
        ):
            self.assertEqual(release.dispatch(["lib", "files"]), "2")
        lookup = gh.call_args.args
        self.assertEqual(lookup[:9], (
            "run", "list", "--workflow", release.WORKFLOW, "--branch", "dev",
            "--event", "workflow_dispatch", "--created",
        ))
        self.assertRegex(lookup[9], r"^>=\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$")

    def test_ambiguous_fallback_never_watches_or_syncs(self):
        matches = [{"databaseId": run, "displayTitle": "Release lib"} for run in (1, 2)]
        with (
            patch.object(release, "gh", side_effect=["", json.dumps(matches)]),
            patch.object(release, "watch") as watch,
            patch.object(release, "sync_dev") as sync,
        ):
            self.assertEqual(release.main(["lib"]), 1)
        self.assertIn("Multiple workflow runs", self.stderr.getvalue())
        watch.assert_not_called()
        sync.assert_not_called()

    def test_failure_and_cancellation_never_sync(self):
        for outcome in ("failure", "cancelled", ""):
            with (
                self.subTest(outcome=outcome),
                patch.object(release, "dispatch", return_value="42"),
                patch.object(release.subprocess, "run", return_value=subprocess.CompletedProcess([], 1)),
                patch.object(release, "gh", return_value=json.dumps({"status": "queued", "conclusion": outcome})),
                patch.object(release, "sync_dev") as sync,
            ):
                self.assertEqual(release.main(["lib", "files"]), 1)
                self.assertIn(f"GitHub reports {outcome or 'queued'}", self.stderr.getvalue())
                sync.assert_not_called()

    def test_sync_failure_names_repo_and_continues_other_released_projects(self):
        with (
            patch.object(release, "dispatch", return_value="42"),
            patch.object(release, "watch"),
            patch.object(release, "sync_dev", side_effect=[ValueError("fetch failed"), None]) as sync,
        ):
            self.assertEqual(release.main(["lib", "files"]), 1)
        self.assertEqual(sync.call_args_list, [call(release.LIB_DIR), call(release.LIB_DIR.parent / "nythera-files")])
        self.assertIn(f"{release.LIB_DIR.name}: dev synchronisation failed: fetch failed", self.stderr.getvalue())


class SynchronisationTests(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        self.enterContext(patch.dict(os.environ, {
            "HOME": str(root),
            "XDG_CONFIG_HOME": str(root / "config"),
            "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_CONFIG_GLOBAL": os.devnull,
            "GIT_AUTHOR_NAME": "Release Test",
            "GIT_AUTHOR_EMAIL": "release-test@example.com",
            "GIT_COMMITTER_NAME": "Release Test",
            "GIT_COMMITTER_EMAIL": "release-test@example.com",
        }))
        self.stdout = io.StringIO()
        self.enterContext(redirect_stdout(self.stdout))
        self.github = root / "github"
        self.repo = root / "nythera-lib"
        self.git(root, "init", "-q", "--initial-branch=dev", str(self.github))
        self.commit(self.github, "before")
        self.git(root, "clone", "-q", "--origin", "github", str(self.github), str(self.repo))
        self.before = self.git(self.repo, "rev-parse", release.DEV_REF)
        self.commit(self.github, "released")
        self.released = self.git(self.github, "rev-parse", release.DEV_REF)

    def git(self, repo, *args):
        return release.command("git", *args, cwd=repo)

    def commit(self, repo, contents):
        (repo / "VERSION").write_text(contents)
        self.git(repo, "add", "VERSION")
        self.git(repo, "commit", "-qm", contents)

    def test_fast_forward_checked_out_dev_and_report_up_to_date(self):
        release.sync_dev(self.repo)
        self.assertEqual(self.git(self.repo, "rev-parse", "HEAD"), self.released)
        self.assertEqual((self.repo / "VERSION").read_text(), "released")
        self.assertIn(f"{self.before} -> {self.released}", self.stdout.getvalue())
        release.sync_dev(self.repo)
        self.assertIn(f"already up to date at {self.released}", self.stdout.getvalue())

    def test_fast_forward_inactive_dev_leaves_branch_index_and_worktree_in_place(self):
        self.git(self.repo, "switch", "-qc", "feature")
        (self.repo / "VERSION").write_text("staged")
        self.git(self.repo, "add", "VERSION")
        (self.repo / "VERSION").write_text("unstaged")
        release.sync_dev(self.repo)
        self.assertEqual(self.git(self.repo, "rev-parse", "--abbrev-ref", "HEAD"), "feature")
        self.assertEqual(self.git(self.repo, "rev-parse", "HEAD"), self.before)
        self.assertEqual(self.git(self.repo, "rev-parse", release.DEV_REF), self.released)
        self.assertEqual(self.git(self.repo, "show", ":VERSION"), "staged")
        self.assertEqual((self.repo / "VERSION").read_text(), "unstaged")

    def test_fast_forward_dev_with_detached_head(self):
        self.git(self.repo, "switch", "-q", "--detach")
        release.sync_dev(self.repo)
        self.assertEqual(self.git(self.repo, "rev-parse", "--abbrev-ref", "HEAD"), "HEAD")
        self.assertEqual(self.git(self.repo, "rev-parse", "HEAD"), self.before)
        self.assertEqual(self.git(self.repo, "rev-parse", release.DEV_REF), self.released)

    def test_diverged_dev_stays_in_place(self):
        self.commit(self.repo, "local")
        local = self.git(self.repo, "rev-parse", "HEAD")
        with self.assertRaisesRegex(ValueError, "Cannot fast-forward dev"):
            release.sync_dev(self.repo)
        self.assertEqual(self.git(self.repo, "rev-parse", release.DEV_REF), local)
        self.assertEqual((self.repo / "VERSION").read_text(), "local")

    def test_conflicting_local_changes_do_not_autostash(self):
        self.git(self.repo, "config", "merge.autoStash", "true")
        (self.repo / "VERSION").write_text("local edits")
        with self.assertRaisesRegex(ValueError, "would be overwritten"):
            release.sync_dev(self.repo)
        self.assertEqual(self.git(self.repo, "rev-parse", release.DEV_REF), self.before)
        self.assertEqual((self.repo / "VERSION").read_text(), "local edits")
        self.assertEqual(self.git(self.repo, "stash", "list"), "")

    def test_refuses_dev_checked_out_in_another_worktree(self):
        self.git(self.repo, "switch", "-qc", "feature")
        linked = self.repo.parent / "linked"
        self.git(self.repo, "worktree", "add", "-q", str(linked), "dev")
        with self.assertRaisesRegex(ValueError, "checked out"):
            release.sync_dev(self.repo)
        self.assertEqual(self.git(self.repo, "rev-parse", release.DEV_REF), self.before)
        self.assertEqual((linked / "VERSION").read_text(), "before")
