import json
from pathlib import Path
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

    def test_first_split_requires_unpublished_modular_successor_even_after_version_change(self):
        release.read.side_effect = lambda project, revision, path, **kw: {
            "VERSION": "0.8.0",
            "packaging/aur/PKGBUILD": "package_nythera-lib-core-git()",
            "packaging/aur/lib-revision": "c" * 40,
            release.COORDINATION: json.dumps({"version": "0.7.0", "consumers": self.next}),
        }.get(path, "present")
        release.published.side_effect = lambda *_: {"outputs": ["nythera-lib-git"]}
        release.coordination.side_effect = lambda *_: {}
        self.next["files"] = self.testing["files"]
        with self.assertRaisesRegex(ValueError, "unpublished Files successor"):
            release.resolve({"lib"})
        self.next["files"] = self.dev["files"]
        with self.assertRaisesRegex(ValueError, "Explicitly authorise"):
            release.resolve({"lib"})
        targets, _, successors = release.resolve({"lib", "files"})
        self.assertEqual(successors, self.next)
        self.assertTrue(targets["files"]["coordinated"])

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

    def test_exact_revision_without_all_outputs_cannot_promote_files(self):
        release_plan = {
            "validation": {"lib": "approved", "aur": {"files": {}, "lib": {}}},
            "promotions": {"lib": {"sha": "approved"}, "files": {"sha": "files"}},
        }
        with (
            patch.object(release, "state", return_value=("previous", "previous")),
            patch.object(release, "published", side_effect=[{}, {"revision": "approved", "outputs": ["nythera-lib-git"]}]),
            patch.object(release, "publish") as publish,
            self.assertRaisesRegex(ValueError, "complete module set"),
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
        approved = {"revision": "approved", "recipe": "current recipe",
                    "outputs": [plan.module_package(m) for m in plan.MODULES]}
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
            patch.object(release, "runs", return_value=[{"status": "completed", "id": 9, "html_url": "run"}]),
            patch.object(release, "api", return_value={"jobs": [publication_job()]}),
            self.assertRaisesRegex(ValueError, "publication did not complete"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})
        update.assert_called_once_with("lib", "testing", "candidate", "previous")

    def test_retry_reruns_exact_testing_sha_and_confirms_aur(self):
        run = {"status": "completed", "id": 9, "html_url": "run"}
        with (
            patch.object(release, "state", side_effect=[("candidate", "previous"), ("candidate", "candidate")]),
            patch.object(release, "tip", return_value="candidate"),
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

    def test_failed_publish_job_blocks_confirmation(self):
        with (
            patch.object(release, "state", return_value=("previous", "previous")),
            patch.object(release, "tip", return_value="candidate"),
            patch.object(release, "update_ref"),
            patch.object(release, "runs", return_value=[{"status": "completed", "id": 9, "html_url": "run"}]),
            patch.object(release, "api", return_value={"jobs": [publication_job("failure")]}),
            self.assertRaisesRegex(ValueError, "publication did not complete"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})

    def test_superseded_promotion_blocks_before_workflow_retry(self):
        with (
            patch.object(release, "state", return_value=("superseded", "previous")),
            patch.object(release, "update_ref") as update,
            self.assertRaisesRegex(ValueError, "testing moved during validation"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"}, "candidate", {})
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


class VersionMigrationGuardTests(unittest.TestCase):
    def test_prepare_and_promote_block_legacy_downgrade_before_pushing_testing(self):
        legacy_aur = {
            "revision": "0e12e1acc22671aafe353501947a6010ca9c65a1",
            "version": "0.1.2.r129.g0e12e1acc226",
            "base_version": "0.1.2",
            "pkgrel": 1,
        }
        lib_aur = {
            "outputs": [plan.module_package(m) for m in plan.MODULES],
            "revision": "a02bac72cbc35f7cf7b626b440b98b30298f9754",
            "version": "0.2.1.r104.ga02bac72cbc3",
            "base_version": "0.2.1",
            "pkgrel": 1,
        }
        dev_sha = "c8db90449122c3c7131abe58948f6307acf0acdd"
        with (
            patch.object(release, "tip", side_effect=lambda p, b: dev_sha if (p, b) == ("files", "dev") else legacy_aur["revision"]),
            patch.object(release, "state", side_effect=lambda p: (lib_aur["revision"], lib_aur["revision"]) if p == "lib" else (legacy_aur["revision"], legacy_aur["revision"])),
            patch.object(release, "coordination", return_value={}),
            patch.object(release, "published", side_effect=lambda p, _: lib_aur if p == "lib" else legacy_aur),
            patch.object(release, "read", return_value="0.1.2"),
            patch.object(release, "needs_lib", return_value=False),
            patch.object(release, "ancestor", return_value=True),
            patch.object(release, "version_pr", return_value=None),
            self.assertRaisesRegex(ValueError, "cannot switch from legacy AUR version"),
        ):
            release.prepare({"files"})

        # Also verify promote() itself blocks before publish() if given a non-advancing plan
        bad_plan = {
            "validation": {"lib": lib_aur["revision"], "aur": {"lib": lib_aur, "files": legacy_aur}},
            "promotions": {"files": {"sha": dev_sha, "previous": legacy_aur["revision"]}},
        }
        with (
            patch.object(release, "state", return_value=(legacy_aur["revision"], legacy_aur["revision"])),
            patch.object(release, "published", side_effect=lambda p, _: lib_aur if p == "lib" else legacy_aur),
            patch.object(release, "read", return_value="0.1.2"),
            patch.object(release, "publish") as publish_mock,
            self.assertRaisesRegex(ValueError, "cannot switch from legacy AUR version"),
        ):
            release.promote(bad_plan, "files")
        publish_mock.assert_not_called()

    def test_prepare_and_promote_allow_legacy_switch_when_version_advances(self):
        legacy_aur = {
            "revision": "0e12e1acc22671aafe353501947a6010ca9c65a1",
            "version": "0.1.2.r129.g0e12e1acc226",
            "base_version": "0.1.2",
            "pkgrel": 1,
        }
        lib_aur = {
            "outputs": [plan.module_package(m) for m in plan.MODULES],
            "revision": "a02bac72cbc35f7cf7b626b440b98b30298f9754",
            "version": "0.2.1.r104.ga02bac72cbc3",
            "base_version": "0.2.1",
            "pkgrel": 1,
        }
        dev_sha = "d" * 40
        with (
            patch.object(release, "tip", side_effect=lambda p, b: dev_sha if (p, b) == ("files", "dev") else legacy_aur["revision"]),
            patch.object(release, "state", side_effect=lambda p: (lib_aur["revision"], lib_aur["revision"]) if p == "lib" else (legacy_aur["revision"], legacy_aur["revision"])),
            patch.object(release, "coordination", return_value={}),
            patch.object(release, "published", side_effect=lambda p, _: lib_aur if p == "lib" else legacy_aur),
            patch.object(release, "read", return_value="0.2.0"),
            patch.object(release, "needs_lib", return_value=False),
            patch.object(release, "ancestor", return_value=True),
            patch.object(release, "version_pr", return_value=None),
        ):
            prepared = release.prepare({"files"})
        self.assertEqual(prepared["promotions"]["files"]["sha"], dev_sha)

        with (
            patch.object(release, "state", return_value=(legacy_aur["revision"], legacy_aur["revision"])),
            patch.object(release, "published", side_effect=lambda p, _: lib_aur if p == "lib" else legacy_aur),
            patch.object(release, "read", return_value="0.2.0"),
            patch.object(release, "publish") as publish_mock,
        ):
            release.promote(prepared, "files")
        publish_mock.assert_called_once()
