import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import call, patch

import plan
import release


class SelectionTests(unittest.TestCase):
    def setUp(self):
        self.dev = {key: str(index) * 40 for index, key in enumerate(plan.REPOSITORIES, 1)}
        self.testing = {key: str(index) * 40 for index, key in enumerate(plan.REPOSITORIES, 4)}
        self.active = {}
        self.next = {}
        self.requires_lib = set()
        for name, implementation in {
            "tip": lambda project, branch: (self.dev if branch == "dev" else self.testing)[project],
            "state": lambda project: (self.testing[project], self.testing[project]),
            "coordination": lambda sha, version=None: self.active if sha == self.testing["lib"] else self.next,
            "read": lambda *_, **kwargs: "0.1.2",
            "published": lambda key, _: {"revision": self.testing[key]},
            "needs_lib": lambda project, _, library, **kwargs:
                project in self.requires_lib and library == self.testing["lib"],
            "ancestor": lambda project, earlier, later: earlier == later or later == self.dev[project],
            "version_pr": lambda *_: None,
        }.items():
            mock = patch.object(release, name, side_effect=implementation)
            mock.start()
            self.addCleanup(mock.stop)

    def test_independent_consumer_uses_published_library_and_never_selects_lib(self):
        targets, library, _ = release.resolve({"files"})
        self.assertEqual(set(targets), {"files"})
        self.assertEqual(library, self.testing["lib"])

    def test_unpublished_lib_requirement_needs_explicit_authorisation(self):
        self.requires_lib.add("files")
        with patch.object(release, "checkpoint") as checkpoint:
            with self.assertRaisesRegex(ValueError, "Explicitly authorise Lib"):
                release.prepare({"files"})
        checkpoint.assert_not_called()

    def test_missing_coordinated_files_blocks_before_merging_versions(self):
        self.next["files"] = self.dev["files"]
        with patch.object(release, "checkpoint") as checkpoint:
            with self.assertRaisesRegex(ValueError, "Explicitly authorise the required coordinated successors: files"):
                release.prepare({"lib"})
        checkpoint.assert_not_called()

    def test_dormant_shell_cannot_be_added_to_a_release(self):
        for requested in ({"shell"}, {"lib", "shell"}, {"files", "shell"}):
            with self.subTest(requested=requested), patch.object(release, "checkpoint") as checkpoint:
                with self.assertRaisesRegex(ValueError, "AUR release participation is disabled for: shell"):
                    release.prepare(requested)
                checkpoint.assert_not_called()
        release.state.assert_not_called()
        release.published.assert_not_called()

    def test_release_validates_only_authorised_active_targets(self):
        self.active["shell"] = "a" * 40
        self.next["shell"] = self.dev["shell"]
        for requested in ({"lib"}, {"files"}, {"lib", "files"}):
            with self.subTest(requested=requested):
                release.state.reset_mock()
                release.published.reset_mock()
                result = release.prepare(requested)
                self.assertEqual(set(result["promotions"]), requested)
                self.assertEqual(result["validation"]["lib"], self.dev["lib"] if "lib" in requested else self.testing["lib"])
                self.assertEqual([entry["project"] for entry in result["validation"]["consumers"]],
                                 ["files"] if "files" in requested else [])
                self.assertEqual(set(result["validation"]["aur"]), requested | {"lib"})
                self.assertNotIn(call("shell"), release.state.call_args_list)
                self.assertNotIn(call("shell", "shell"), release.published.call_args_list)

    def test_consumer_release_requires_current_publication_workflow(self):
        with (
            patch.object(release, "read", return_value=None),
            patch.object(release, "checkpoint") as checkpoint,
            self.assertRaisesRegex(ValueError, "Lib testing needs the active-project publication workflow"),
        ):
            release.prepare({"files"})
        checkpoint.assert_not_called()

    def test_merged_coordinated_successor_is_recorded_before_validation(self):
        self.next = {"files": self.dev["files"], "shell": self.dev["shell"]}
        merged, coordinated = "a" * 40, "b" * 40
        with (
            patch.object(release, "checkpoint", side_effect=[self.dev["lib"], merged]),
            patch.object(release, "record_successors", return_value=coordinated) as record,
        ):
            result = release.prepare({"lib", "files"})
        record.assert_called_once_with(self.dev["lib"], {"files": merged, "shell": self.dev["shell"]})
        self.assertEqual(result["validation"]["lib"], coordinated)
        self.assertEqual(result["promotions"]["files"]["sha"], merged)
        self.assertEqual(result["validation"]["consumers"][0], {"project": "files", "sha": merged})

    def test_published_handoff_keeps_exact_sha_and_ignores_new_pr(self):
        self.active["files"] = "a" * 40
        with patch.object(release, "history_parent", return_value=None):
            targets, _, _ = release.resolve({"files"})
        self.assertEqual(targets["files"]["source"], "a" * 40)
        release.version_pr.assert_not_called()

    def test_unfinished_handoff_blocks_a_new_lib_release(self):
        self.active["files"] = "a" * 40
        with self.assertRaisesRegex(ValueError, "Complete the current Lib handoff"):
            release.resolve({"lib"})


def publication_job(conclusion="success", retained=True):
    return {"name": "aur / publish", "conclusion": conclusion, "steps": [
        {"name": "Restore retained validation outputs", "conclusion": "success" if retained else "skipped"},
    ]}


class TransitionTests(unittest.TestCase):
    def test_existing_consumer_pin_and_package_bounds_are_checked(self):
        with (
            patch.object(release, "read", side_effect=[
                "a" * 40, None, "depends=('nythera-lib-git>=0.1.1' 'nythera-lib-git<0.2.0')", "0.1.0",
                None, "depends=('nythera-lib-git>=0.1.1' 'nythera-lib-git<0.2.0')", "0.1.1",
            ]),
            patch.object(release, "ancestor", return_value=False),
        ):
            self.assertTrue(release.needs_lib("files", "consumer", "published"))
            self.assertTrue(release.needs_lib("files", "consumer", "published"))
            self.assertFalse(release.needs_lib("files", "consumer", "candidate"))

    def test_history_reconciliation_keeps_source_tree_and_both_parents(self):
        source = "a" * 40
        testing = "b" * 40
        base = "c" * 40
        tree = {"sha": "d" * 40}
        with (
            patch.object(release, "tip", return_value=source),
            patch.object(release, "ancestor", side_effect=[False, True]),
            patch.object(release, "commit", side_effect=[
                {"tree": tree, "parents": [{"sha": "e" * 40}, {"sha": base}]},
                {"tree": tree},
                {"tree": tree},
            ]),
            patch.object(release, "api", return_value={"sha": "f" * 40}) as api,
            patch.object(release, "update_ref") as update,
        ):
            target = {"source": source, "testing": testing, "pr": None}
            target["parent"] = release.history_parent("files", target)
            self.assertEqual(release.checkpoint("files", target), "f" * 40)
        self.assertEqual(api.call_args.args[3]["parents"], [source, testing])
        self.assertEqual(api.call_args.args[3]["tree"], tree["sha"])
        update.assert_called_once_with("files", "dev", "f" * 40, source)

    def test_pr_merge_pins_head_and_rejects_unexpected_parents(self):
        with (
            patch.object(release, "tip", return_value="expected"),
            patch.object(release, "commit", return_value={"parents": [{"sha": "raced"}, {"sha": "head"}]}),
            patch.object(release, "api", return_value={"sha": "merged", "merged": True}) as api,
            self.assertRaisesRegex(ValueError, "dev moved while merging"),
        ):
            release.checkpoint("files", {"source": "expected", "pr": {"number": 4, "head": {"sha": "head"}}})
        api.assert_called_once_with("files", "pulls/4/merge", "PUT", {"sha": "head", "merge_method": "merge"})

    def test_consumer_promotion_requires_exact_published_lib(self):
        release_plan = {
            "validation": {"lib": "approved", "aur": {"files": {}, "lib": {"revision": "previous"}}},
            "promotions": {"files": {"sha": "files"}},
        }
        with (
            patch.object(release, "state", return_value=("old-files", "old-files")),
            patch.object(release, "published", side_effect=[{}, {"revision": "previous"}]),
            patch.object(release, "publish") as publish,
            self.assertRaisesRegex(ValueError, "current published Lib"),
        ):
            release.promote(release_plan, "files")
        publish.assert_not_called()

    def test_consumer_promotion_uses_the_newly_published_exact_lib(self):
        baseline = {"files": {"revision": "previous"}, "lib": {"revision": "old-lib"}}
        promotion = {"sha": "files"}
        release_plan = {
            "validation": {"lib": "approved", "aur": baseline},
            "promotions": {"lib": {"sha": "approved"}, "files": promotion},
        }
        approved = {"revision": "approved", "recipe": "current recipe"}
        with (
            patch.object(release, "state", return_value=("previous", "previous")),
            patch.object(release, "published", side_effect=[baseline["files"], approved]),
            patch.object(release, "publish") as publish,
        ):
            release.promote(release_plan, "files")
        publish.assert_called_once_with("files", promotion, "approved", {"files": baseline["files"], "lib": approved})

    def test_changed_selected_consumer_baseline_blocks_lib_promotion(self):
        release_plan = {
            "validation": {"lib": "approved", "aur": {
                "lib": {"revision": "old-lib"}, "files": {"revision": "previous", "recipe": "old-recipe"},
            }},
            "promotions": {"lib": {"sha": "approved"}},
        }
        with (
            patch.object(release, "state", return_value=("old-lib", "old-lib")),
            patch.object(release, "published", side_effect=[
                {"revision": "old-lib"}, {"revision": "previous", "recipe": "changed"},
            ]),
            patch.object(release, "publish") as publish,
            self.assertRaisesRegex(ValueError, "Published files changed during validation"),
        ):
            release.promote(release_plan, "lib")
        publish.assert_not_called()

    def test_dormant_shell_baseline_is_ignored_during_lib_promotion(self):
        baseline = {"revision": "old-lib"}
        promotion = {"sha": "approved"}
        release_plan = {
            "validation": {"lib": "approved", "aur": {"lib": baseline, "shell": None}},
            "promotions": {"lib": promotion, "shell": {"sha": "shell", "previous": "old-shell"}},
        }
        with (
            patch.object(release, "state", return_value=("old-lib", "old-lib")),
            patch.object(release, "tip") as tip,
            patch.object(release, "published", return_value=baseline) as published,
            patch.object(release, "publish") as publish,
        ):
            release.promote(release_plan, "lib")
            release.promote(release_plan, "shell")
        tip.assert_not_called()
        published.assert_called_once_with("lib", "lib")
        publish.assert_called_once_with("lib", promotion, "approved", {"lib": baseline})

    def test_successful_workflow_without_matching_aur_revision_blocks_publication(self):
        with (
            patch.object(release, "state", side_effect=[("previous", "previous"), ("candidate", "previous")]),
            patch.object(release, "tip", return_value="candidate"),
            patch.object(release, "update_ref") as update,
            patch.object(release, "register_handoff") as register,
            patch.object(release, "runs", return_value=[{"status": "completed", "id": 9, "html_url": "run"}]),
            patch.object(release, "api", return_value={"jobs": [publication_job()]}),
            self.assertRaisesRegex(ValueError, "publication did not complete"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})
        register.assert_called_once_with("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {}, retry=False)
        update.assert_called_once_with("lib", "testing", "candidate", "previous")

    def test_retry_reruns_exact_testing_sha_and_confirms_aur(self):
        run = {"status": "completed", "id": 9, "html_url": "run"}
        with (
            patch.object(release, "state", side_effect=[("candidate", "previous"), ("candidate", "candidate")]),
            patch.object(release, "tip", return_value="candidate"),
            patch.object(release, "register_handoff"),
            patch.object(release, "update_ref") as update,
            patch.object(release, "runs", return_value=[run]),
            patch.object(release.time, "sleep"),
            patch.object(release, "api", side_effect=[
                {"jobs": [publication_job("failure")]}, None,
                {"jobs": [publication_job()]},
            ]) as api,
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})
        update.assert_not_called()
        self.assertIn(call("lib", "actions/runs/9/rerun-failed-jobs", "POST"), api.call_args_list)

    def test_ordinary_publisher_cannot_confirm_an_orchestrated_promotion(self):
        with (
            patch.object(release, "state", return_value=("previous", "previous")),
            patch.object(release, "tip", return_value="candidate"),
            patch.object(release, "register_handoff"),
            patch.object(release, "update_ref"),
            patch.object(release, "runs", return_value=[{"status": "completed", "id": 9, "html_url": "run"}]),
            patch.object(release, "api", return_value={"jobs": [publication_job(retained=False)]}),
            self.assertRaisesRegex(ValueError, "publication did not complete"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})

    def test_superseded_promotion_blocks_before_handoff_or_workflow_retry(self):
        with (
            patch.object(release, "state", return_value=("superseded", "previous")),
            patch.object(release, "register_handoff") as register,
            patch.object(release, "update_ref") as update,
            self.assertRaisesRegex(ValueError, "testing moved during validation"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})
        register.assert_not_called()
        update.assert_not_called()


class ValidationPlanTests(unittest.TestCase):
    def test_reusable_workflow_plan_uses_only_exact_validation_revisions(self):
        with TemporaryDirectory() as fixture:
            output = Path(fixture, "output")
            plan_json = json.dumps({
                "lib": "a" * 40,
                "consumers": [{"project": "files", "sha": "b" * 40}, {"project": "shell", "sha": "unused"}],
                "aur": {"shell": None},
            })
            with (
                patch.dict(plan.os.environ, GITHUB_OUTPUT=str(output)),
                patch.object(plan, "git", return_value="d" * 40),
                patch.object(plan, "published") as published,
            ):
                plan.plan_release(plan_json, fixture)
                published.assert_not_called()
            result = dict(line.split("=", 1) for line in output.read_text().splitlines())
        self.assertEqual(result["lib"], "a" * 40)
        self.assertEqual(result["aur"], "{}")
        self.assertEqual([item["sha"] for item in json.loads(result["matrix"])["include"]], ["b" * 40])

    def test_lib_only_has_no_consumer_matrix_jobs(self):
        with TemporaryDirectory() as fixture:
            output = Path(fixture, "output")
            selection = {"lib": "a" * 40, "consumers": [], "aur": {"lib": {"revision": "b" * 40}}}
            with (
                patch.dict(plan.os.environ, GITHUB_OUTPUT=str(output)),
                patch.object(plan, "git", return_value="c" * 40),
                patch.object(plan, "published", return_value=selection["aur"]["lib"]),
            ):
                plan.plan_release(json.dumps(selection), fixture)
            result = dict(line.split("=", 1) for line in output.read_text().splitlines())
        self.assertEqual(result["has_consumers"], "false")
        self.assertEqual(json.loads(result["matrix"]), {"include": []})


class ConsumerBoundRefreshTests(unittest.TestCase):
    def _consumer_files(self, minimum, upper):
        return {
            "meson.build": (
                "nythera_lib_dep = dependency('nythera-lib', method: 'pkg-config',\n"
                f"  version: ['>={minimum}', '<{upper}'], static: false, allow_fallback: false)\n"
            ),
            "packaging/arch/PKGBUILD": f"depends=('nythera-lib>={minimum}' 'nythera-lib<{upper}' libnythera_lib.so)\n",
            "packaging/aur/PKGBUILD": f"depends=('nythera-lib-git>={minimum}' 'nythera-lib-git<{upper}' libnythera_lib.so)\n",
        }

    def test_lib_release_refreshes_files_testing_and_shell_dev_without_releasing_app_versions(self):
        lib_sha = "1" * 40
        lib_prev = "0" * 40
        files_dev = "2" * 40
        files_testing = "3" * 40
        shell_dev = "4" * 40
        files_refresh = "5" * 40
        files_dev_merged = "6" * 40
        shell_dev_updated = "7" * 40
        trees = {
            files_dev: self._consumer_files("0.1.1", "0.2.2"),
            files_testing: self._consumer_files("0.1.1", "0.2.1"),
            shell_dev: self._consumer_files("0.1.0", "0.2.1"),
        }
        tips = {"lib": {"dev": lib_sha, "testing": lib_prev}, "files": {"dev": files_dev, "testing": files_testing}, "shell": {"dev": shell_dev}}
        created_commits = []

        def fake_read(project, revision, path, optional=False, *, strip=True):
            if project == "lib" and path == "VERSION":
                return "0.2.1"
            if project == "lib" and path == "packaging/aur/participation.py":
                return "ACTIVE_PROJECTS = ('lib', 'files')"
            if path in trees.get(revision, {}):
                text = trees[revision][path]
                return text.strip() if strip else text
            if optional:
                return None
            raise AssertionError(f"Unexpected read({project}, {revision}, {path})")

        def fake_api(project, endpoint, method="GET", data=None):
            if endpoint == "git/trees" and method == "POST":
                new_tree = f"tree-{project}-{len(created_commits)}"
                base = dict(trees[files_testing if project == "files" and data["base_tree"] == f"tree-{files_testing}" else tips[project]["dev"]])
                for entry in data["tree"]:
                    base[entry["path"]] = entry["content"]
                trees[new_tree] = base
                return {"sha": new_tree}
            if endpoint == "git/commits" and method == "POST":
                created_commits.append((project, data))
                if project == "files" and data["parents"] == [files_testing]:
                    trees[files_refresh] = trees[data["tree"]]
                    return {"sha": files_refresh}
                if project == "files":
                    return {"sha": files_dev_merged}
                return {"sha": shell_dev_updated}
            if endpoint.startswith("git/commits/") and method == "GET":
                rev = endpoint.removeprefix("git/commits/")
                return {"tree": {"sha": f"tree-{rev}"}}
            raise AssertionError(f"Unexpected api({project}, {endpoint}, {method})")

        with (
            patch.object(release, "tip", side_effect=lambda project, branch: tips[project][branch]),
            patch.object(release, "state", side_effect=lambda project: (tips[project]["testing"], tips[project]["testing"])),
            patch.object(release, "published", side_effect=lambda key, _: {"revision": tips[key]["testing"]}),
            patch.object(release, "read", side_effect=fake_read),
            patch.object(release, "ancestor", side_effect=lambda project, a, b: a == b or (project == "lib" and a == lib_prev and b == lib_sha)),
            patch.object(release, "version_pr", return_value=None),
            patch.object(release, "update_ref", side_effect=lambda project, branch, rev, prev: tips[project].__setitem__(branch, rev)),
            patch.object(release, "api", side_effect=fake_api),
        ):
            result = release.prepare({"lib"})

        self.assertEqual(result["validation"]["lib"], lib_sha)
        self.assertEqual(result["validation"]["consumers"], [{"project": "files", "sha": files_refresh}])
        self.assertEqual(set(result["promotions"]), {"lib", "files"})
        self.assertEqual(result["promotions"]["files"], {"sha": files_refresh, "previous": files_testing})
        self.assertEqual(set(result["validation"]["aur"]), {"lib", "files"})
        self.assertEqual(tips["shell"]["dev"], shell_dev_updated)
        self.assertEqual(tips["files"]["dev"], files_dev_merged)
        # Testing refresh commit branches from files_testing and dev merges it cleanly.
        self.assertEqual(created_commits[0][1]["parents"], [shell_dev])
        self.assertTrue(created_commits[0][1]["message"].startswith("chore(deps):"))
        self.assertEqual(created_commits[1][1]["parents"], [files_testing])
        self.assertEqual(created_commits[2][1]["parents"], [files_dev, files_refresh])

    def test_lib_release_skips_consumer_refresh_when_testing_already_satisfies_lib(self):
        lib_sha = "1" * 40
        files_dev = "2" * 40
        files_testing = "3" * 40
        shell_dev = "4" * 40
        trees = {
            files_dev: self._consumer_files("0.1.1", "0.2.2"),
            files_testing: self._consumer_files("0.1.1", "0.2.2"),
            shell_dev: self._consumer_files("0.1.0", "0.2.2"),
        }
        tips = {"lib": {"dev": lib_sha, "testing": lib_sha}, "files": {"dev": files_dev, "testing": files_testing}, "shell": {"dev": shell_dev}}

        def fake_read(project, revision, path, optional=False, *, strip=True):
            if project == "lib" and path == "VERSION":
                return "0.2.1"
            if project == "lib" and path == "packaging/aur/participation.py":
                return "ACTIVE_PROJECTS = ('lib', 'files')"
            if path in trees.get(revision, {}):
                text = trees[revision][path]
                return text.strip() if strip else text
            return None if optional else "0.2.1"

        with (
            patch.object(release, "tip", side_effect=lambda project, branch: tips[project][branch]),
            patch.object(release, "state", side_effect=lambda project: (tips[project]["testing"], tips[project]["testing"])),
            patch.object(release, "published", side_effect=lambda key, _: {"revision": tips[key]["testing"]}),
            patch.object(release, "read", side_effect=fake_read),
            patch.object(release, "ancestor", return_value=True),
            patch.object(release, "version_pr", return_value=None),
            patch.object(release, "api", side_effect=AssertionError("No GitHub writes expected")),
        ):
            result = release.prepare({"lib"})

        self.assertEqual(result["validation"]["consumers"], [])
        self.assertEqual(set(result["promotions"]), {"lib"})

    def test_lib_release_does_not_bypass_unsatisfied_lib_revision_or_lower_bound(self):
        lib_sha = "1" * 40
        files_testing = "3" * 40
        trees = {files_testing: self._consumer_files("0.3.0", "0.3.1")}
        with (
            patch.object(release, "read", side_effect=lambda project, rev, path, optional=False, **_: (
                "0.2.1" if project == "lib" and path == "VERSION"
                else trees[rev][path] if path in trees.get(rev, {})
                else ("9" * 40 if path == "packaging/aur/lib-revision" else None)
            )),
            patch.object(release, "ancestor", return_value=False),
        ):
            self.assertFalse(release.testing_needs_upper_bound_refresh("files", files_testing, lib_sha, "0.2.2"))

    def test_real_git_refresh_preserves_version_and_fast_forward_ancestry(self):
        with TemporaryDirectory() as repo:
            def run_git(*args, stdin=None):
                return subprocess.check_output(
                    ["git", "-C", repo, *args], input=stdin, text=True
                ).strip()

            def commit_tree(tree_sha, parents, message):
                args = ["commit-tree", tree_sha]
                for parent in parents:
                    args.extend(["-p", parent])
                args.extend(["-m", message])
                return run_git(*args)

            run_git("init", "-b", "dev")
            run_git("config", "user.name", "Test")
            run_git("config", "user.email", "test@example.com")

            for path, content in self._consumer_files("0.1.1", "0.2.1").items():
                target = Path(repo, path)
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(content)
            Path(repo, "VERSION").write_text("0.1.2\n")
            Path(repo, "feature.txt").write_text("base\n")
            run_git("add", ".")
            run_git("commit", "-m", "chore: release 0.1.2")
            testing_sha = run_git("rev-parse", "HEAD")
            run_git("branch", "testing", testing_sha)

            # Advance dev with an unreleased feature and an upper-limit bump.
            Path(repo, "feature.txt").write_text("unreleased\n")
            run_git("add", "feature.txt")
            run_git("commit", "-m", "feat: unreleased feature")
            for path, content in self._consumer_files("0.1.1", "0.2.2").items():
                Path(repo, path).write_text(content)
            run_git("add", ".")
            run_git("commit", "-m", "chore(deps): set NytheraLib upper limit to <0.2.2")
            dev_sha = run_git("rev-parse", "HEAD")
            dev_tree = run_git("rev-parse", "dev^{tree}")

            # Simulate refresh_consumer_testing_bounds against real git objects.
            run_git("checkout", "--detach", testing_sha)
            for path, content in self._consumer_files("0.1.1", "0.2.2").items():
                Path(repo, path).write_text(content)
            run_git("add", ".")
            refresh_tree = run_git("write-tree")
            refresh_sha = commit_tree(refresh_tree, [testing_sha], "chore(deps): set NytheraLib upper limit to <0.2.2")
            dev_merged = commit_tree(
                dev_tree, [dev_sha, refresh_sha], "chore(deps): record NytheraLib <0.2.2 testing constraint refresh"
            )
            run_git("update-ref", "refs/heads/dev", dev_merged)
            run_git("update-ref", "refs/heads/testing", refresh_sha)

            changed = set(run_git("diff", "--name-only", testing_sha, refresh_sha).splitlines())
            self.assertEqual(changed, {"meson.build", "packaging/arch/PKGBUILD", "packaging/aur/PKGBUILD"})
            self.assertEqual(run_git("show", f"{refresh_sha}:VERSION"), "0.1.2")
            self.assertEqual(run_git("show", f"{refresh_sha}:feature.txt"), "base")
            run_git("merge-base", "--is-ancestor", testing_sha, refresh_sha)
            run_git("merge-base", "--is-ancestor", refresh_sha, dev_merged)
            first_parent_versions = run_git("log", "--first-parent", "--format=%H", "dev", "--", "VERSION").splitlines()
            self.assertEqual(first_parent_versions, [testing_sha])
