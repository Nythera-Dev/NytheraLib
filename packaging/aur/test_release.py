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
            "read": lambda *_: "0.1.2",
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

    def test_unpublished_requirement_adds_lib_and_affected_consumer(self):
        self.requires_lib.add("files")
        self.next["shell"] = self.dev["shell"]
        targets, library, pins = release.resolve({"files"})
        self.assertEqual(set(targets), {"files", "lib", "shell"})
        self.assertEqual(library, self.dev["lib"])
        self.assertEqual(pins, self.next)

    def test_independent_lib_validates_published_consumers(self):
        result = release.prepare({"lib"})
        self.assertEqual(set(result["promotions"]), {"lib"})
        self.assertEqual(result["validation"]["consumers"], [
            {"project": key, "sha": self.testing[key]} for key in release.CONSUMERS
        ])

    def test_release_validates_new_and_published_consumer_when_not_coordinated(self):
        result = release.prepare({"lib", "files"})
        self.assertEqual(result["validation"]["consumers"], [
            {"project": "files", "sha": self.dev["files"]},
            {"project": "files", "sha": self.testing["files"]},
            {"project": "shell", "sha": self.testing["shell"]},
        ])

    def test_merged_coordinated_successor_is_recorded_before_validation(self):
        self.next["files"] = self.dev["files"]
        merged, coordinated = "a" * 40, "b" * 40
        with (
            patch.object(release, "checkpoint", side_effect=[self.dev["lib"], merged]),
            patch.object(release, "record_successors", return_value=coordinated) as record,
        ):
            result = release.prepare({"lib"})
        record.assert_called_once_with(self.dev["lib"], {"files": merged})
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
        release_plan = {"validation": {"lib": "approved"}, "promotions": {"files": {"sha": "files"}}}
        with patch.object(release, "state", return_value=("approved", "previous")), patch.object(release, "publish") as publish:
            with self.assertRaisesRegex(ValueError, "current published Lib"):
                release.promote(release_plan, "files")
        publish.assert_not_called()

    def test_changed_compatibility_baseline_blocks_lib_promotion(self):
        release_plan = {
            "validation": {"lib": "approved"},
            "promotions": {"lib": {"sha": "approved"}},
            "compatibility_baselines": {"files": {"testing": "previous", "published": "previous", "fallback": None}},
        }
        with (
            patch.object(release, "state", side_effect=[("changed", "changed"), ("old-lib", "old-lib")]),
            patch.object(release, "publish") as publish,
            self.assertRaisesRegex(ValueError, "changed during Lib validation"),
        ):
            release.promote(release_plan, "lib")
        publish.assert_not_called()

    def test_successful_workflow_without_matching_aur_revision_blocks_publication(self):
        with (
            patch.object(release, "state", side_effect=[("previous", "previous"), ("candidate", "previous")]),
            patch.object(release, "tip", return_value="candidate"),
            patch.object(release, "update_ref") as update,
            patch.object(release, "runs", return_value=[{"status": "completed", "id": 9, "html_url": "run"}]),
            patch.object(release, "api", return_value={"jobs": [{"name": "aur / publish", "conclusion": "success"}]}),
            self.assertRaisesRegex(ValueError, "publication did not complete"),
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"})
        update.assert_called_once_with("lib", "testing", "candidate", "previous")

    def test_retry_reruns_exact_testing_sha_and_confirms_aur(self):
        run = {"status": "completed", "id": 9, "html_url": "run"}
        with (
            patch.object(release, "state", side_effect=[("candidate", "previous"), ("candidate", "candidate")]),
            patch.object(release, "tip", return_value="candidate"),
            patch.object(release, "runs", return_value=[run]),
            patch.object(release.time, "sleep"),
            patch.object(release, "api", side_effect=[
                {"jobs": [{"name": "publish", "conclusion": "failure"}]}, None,
                {"jobs": [{"name": "publish", "conclusion": "success"}]},
            ]) as api,
        ):
            release.publish("lib", {"sha": "candidate", "previous": "previous"})
        self.assertIn(call("lib", "actions/runs/9/rerun", "POST"), api.call_args_list)


class ValidationPlanTests(unittest.TestCase):
    def test_reusable_workflow_plan_uses_only_exact_validation_revisions(self):
        with TemporaryDirectory() as fixture:
            output = Path(fixture, "output")
            plan_json = json.dumps({
                "lib": "a" * 40,
                "consumers": [{"project": "files", "sha": "b" * 40}, {"project": "files", "sha": "c" * 40}],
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
        self.assertEqual([item["sha"] for item in json.loads(result["matrix"])["include"]], ["b" * 40, "c" * 40])
