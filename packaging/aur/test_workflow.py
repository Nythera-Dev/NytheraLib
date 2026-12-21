from email.message import Message
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import call, patch
from urllib.error import HTTPError
import zipfile

import plan
import reuse


class PlanTests(unittest.TestCase):
    def setUp(self):
        fixture = tempfile.TemporaryDirectory()
        self.addCleanup(fixture.cleanup)
        self.source = Path(fixture.name)
        self.aur = self.source / "packaging/aur"
        self.aur.mkdir(parents=True)
        self.output = self.source / "output"
        (self.source / "VERSION").write_text("0.2.0\n")

    def resolve(self, project, release, library_ref=""):
        snapshots = {
            "lib": {"revision": "a" * 40},
            "files": {"revision": "b" * 40},
            "shell": {"revision": "c" * 40},
        }

        def git(*args):
            if args[0] == "-C":
                return "d" * 40
            return f"{'e' * 40}\trefs/heads/dev"

        with (
            patch.dict(os.environ, {"GITHUB_OUTPUT": str(self.output)}),
            patch.object(plan, "git", side_effect=git),
            patch.object(plan, "published", side_effect=lambda key, _: snapshots[key]) as read,
        ):
            plan.plan(project, self.source, self.source, release, library_ref)
        result = dict(line.split("=", 1) for line in self.output.read_text().splitlines())
        return result, read

    def test_development_build_only_validates_triggering_consumer(self):
        result, read = self.resolve("files", False)
        read.assert_not_called()
        self.assertEqual(result["lib"], "e" * 40)
        self.assertEqual([job["project"] for job in json.loads(result["matrix"])["include"]], ["files"])

    def test_consumer_release_uses_the_published_lib_and_tracks_minimum_revision(self):
        (self.aur / "lib-revision").write_text("f" * 40)
        result, read = self.resolve("files", True, "dev")
        self.assertEqual(result["lib"], "a" * 40)
        self.assertEqual(result["required"], "f" * 40)
        self.assertEqual(set(json.loads(result["aur"])), {"lib", "files"})
        self.assertEqual(read.call_args_list, [call("files", "files"), call("lib", "files")])

    def test_shell_development_ci_keeps_its_own_validation(self):
        result, read = self.resolve("shell", False)
        read.assert_not_called()
        self.assertEqual([job["project"] for job in json.loads(result["matrix"])["include"]], ["shell"])

    def test_shell_testing_publication_is_disabled(self):
        with patch.object(plan, "published") as read, self.assertRaisesRegex(ValueError, "disabled for shell"):
            plan.plan("shell", self.source, self.source, True, "")
        read.assert_not_called()

    def test_lib_dev_build_targets_files_only(self):
        result, read = self.resolve("lib", False)
        read.assert_not_called()
        self.assertEqual([job["project"] for job in json.loads(result["matrix"])["include"]], ["files"])

    def test_lib_publication_uses_only_the_explicit_coordinated_successor(self):
        (self.aur / "coordination.json").write_text(json.dumps({
            "version": "0.2.0",
            "consumers": {"files": "f" * 40, "shell": "dormant"},
        }))
        result, read = self.resolve("lib", True)
        matrix = {job["project"]: job for job in json.loads(result["matrix"])["include"]}
        self.assertEqual(matrix["files"]["sha"], "f" * 40)
        self.assertEqual(matrix["files"]["published"], "b" * 40)
        self.assertEqual(set(matrix), {"files"})
        self.assertEqual(read.call_args_list, [call("lib", "lib"), call("files", "lib")])
        self.assertEqual(set(json.loads(result["aur"])), {"lib", "files"})


class PromotionTests(unittest.TestCase):
    def test_first_coordinated_publication_accepts_validated_revision(self):
        with patch.object(plan, "git", return_value="a" * 40):
            plan.verify_promotion("source", "a" * 40, "")

    def test_first_coordinated_publication_rejects_unvalidated_successor(self):
        result = subprocess.CompletedProcess([], 1)
        with (patch.object(plan, "git", return_value="b" * 40),
              patch.object(plan.subprocess, "run", return_value=result),
              self.assertRaisesRegex(SystemExit, "Publish the validated consumer commit")):
            plan.verify_promotion("source", "a" * 40, "c" * 40)

    def test_later_publication_can_follow_validated_revision(self):
        result = subprocess.CompletedProcess([], 0)
        with (patch.object(plan, "git", return_value="b" * 40),
              patch.object(plan.subprocess, "run", return_value=result) as ancestry):
            plan.verify_promotion("source", "a" * 40, "c" * 40)
        self.assertEqual(ancestry.call_args.args[0][-2:], ["a" * 40, "c" * 40])


class ReuseTests(unittest.TestCase):
    def test_lib_and_files_artifact_fallback_does_not_query_shell(self):
        for project in ("lib", "files"):
            with self.subTest(project=project), patch.object(reuse, "query", return_value={"artifacts": []}) as query:
                reuse.reuse_consumer_build("artifact", Path("."), project)
            query.assert_called_once_with(reuse.REPOSITORIES["files"], "/actions/artifacts?name=artifact&per_page=100")

    def test_download_keeps_the_package_and_hidden_publication_metadata(self):
        data = io.BytesIO()
        files = {
            "nythera-lib-git-0.1.0-1-x86_64.pkg.tar.zst": b"package",
            "metadata/lib/PKGBUILD": b"pkgver=0.1.0\npkgrel=1\n",
            "metadata/lib/.SRCINFO": (
                "pkgbase = nythera-lib-git\npkgver = 0.1.0\npkgrel = 1\nprovides = nythera-lib=0.1.0\n"
                + "".join(f"provides = {plan.module_soname(module)}=1-64\n" for module in plan.MODULES)
                + "pkgname = nythera-lib-git\n"
            ).encode(),
        }
        with zipfile.ZipFile(data, "w") as archive:
            for name, contents in files.items():
                archive.writestr(name, contents)
        artifact = {"id": 1, "name": "lib-artifact", "expired": False,
                    "digest": f"sha256:{hashlib.sha256(data.getvalue()).hexdigest()}"}
        data.seek(0)
        with tempfile.TemporaryDirectory() as destination, patch.object(reuse, "request", return_value=data):
            self.assertTrue(reuse.download(reuse.LIB, artifact, "lib-artifact", Path(destination)))
            for name, contents in files.items():
                self.assertEqual(Path(destination, name).read_bytes(), contents)

    def simulate(self, jobs, artifacts=()):
        def query(repo, path):
            if "workflows" in path:
                return {"workflow_runs": [{"id": 1, "head_branch": "dev"}]}
            if "jobs" in path:
                job = next(jobs)
                if isinstance(job, HTTPError):
                    raise job
                return {"jobs": [job]}
            if "artifacts" in path:
                return {"artifacts": artifacts}
            return {"status": "completed"}

        return (
            patch.object(reuse, "query", side_effect=query),
            patch.object(reuse, "download", return_value=bool(artifacts)),
            patch.object(reuse, "reuse_consumer_build"),
            patch.object(reuse.time, "sleep"),
        )

    def test_waits_for_pending_lib_job_then_reuses_artifact(self):
        running = {"name": "Build NytheraLib (artifact)", "status": "in_progress"}
        success = {"name": "Build NytheraLib (artifact)", "status": "completed", "conclusion": "success"}
        api, fetch, fallback, sleep = self.simulate(iter([running, success]), [{"id": 2}])
        with api, fetch as download, fallback as search, sleep as wait, patch("sys.stdout", io.StringIO()):
            reuse.reuse("a" * 40, "lib-artifact", Path("."))
        wait.assert_called_once()
        download.assert_called_once()
        search.assert_not_called()

    def test_transient_producer_jobs_errors_retry_then_reuse_artifact(self):
        jobs = iter([
            HTTPError(None, 502, "Bad Gateway", None, io.BytesIO()),
            HTTPError(None, 503, "Service Unavailable", None, io.BytesIO()),
            {"name": "Build NytheraLib (artifact)", "status": "completed", "conclusion": "success"},
        ])
        artifact = {"id": 2, "name": "lib-artifact"}
        api, fetch, fallback, sleep = self.simulate(jobs, [artifact])
        with api as query, fetch as download, fallback as search, sleep as wait, patch("sys.stdout", io.StringIO()):
            reuse.reuse("a" * 40, "lib-artifact", Path("."))
        self.assertEqual([call.args for call in query.call_args_list[1:4]], [
            (reuse.LIB, "/actions/runs/1/jobs?per_page=100")
        ] * 3)
        self.assertEqual([call.args for call in wait.call_args_list], [(2,), (4,)])
        download.assert_called_once_with(reuse.LIB, artifact, "lib-artifact", Path("."))
        search.assert_not_called()

    def test_exhausted_producer_jobs_retries_report_endpoint_and_request_id(self):
        headers = Message()
        headers["X-GitHub-Request-Id"] = "example-request-id"
        jobs = (HTTPError(None, 502, "Bad Gateway", headers, io.BytesIO()) for _ in range(5))
        api, fetch, fallback, sleep = self.simulate(jobs)
        with (api as query, fetch as download, fallback as search, sleep as wait,
              patch("sys.stdout", io.StringIO()), self.assertRaises(RuntimeError) as failure):
            reuse.reuse("a" * 40, "lib-artifact", Path("."))
        self.assertIn("Nythera-Dev/NytheraLib producer run 1 after five attempts", str(failure.exception))
        self.assertIn(f"GET {reuse.API}/repos/{reuse.LIB}/actions/runs/1/jobs?per_page=100", str(failure.exception))
        self.assertIn("HTTP 502 (GitHub request ID: example-request-id)", str(failure.exception))
        self.assertEqual(query.call_count, 6)
        self.assertEqual([call.args for call in wait.call_args_list], [(2,), (4,), (8,), (16,)])
        download.assert_not_called()
        search.assert_not_called()

    def test_failed_required_library_does_not_fall_back(self):
        failed = {"name": "Build NytheraLib (artifact)", "status": "completed", "conclusion": "failure"}
        api, fetch, fallback, sleep = self.simulate(iter([failed]))
        with api, fetch, fallback as search, sleep, self.assertRaises(SystemExit):
            reuse.reuse("a" * 40, "lib-artifact", Path("."))
        search.assert_not_called()

    def test_testing_producer_only_waits_for_dev(self):
        runs = {"workflow_runs": [{"id": 1, "head_branch": "testing"}]}
        with (patch.object(reuse, "query", return_value=runs) as api,
              patch.object(reuse, "reuse_consumer_build") as search):
            reuse.reuse("a" * 40, "lib-artifact", Path("."), dev_only=True)
        api.assert_called_once()
        search.assert_called_once()

    def test_incompatible_lib_build_failure_allows_fallback(self):
        failed = {"name": "Build NytheraLib (old-toolchain)", "status": "completed", "conclusion": "failure"}
        api, fetch, fallback, sleep = self.simulate(iter([failed]))
        with api, fetch, fallback as search, sleep:
            reuse.reuse("a" * 40, "lib-artifact", Path("."))
        search.assert_called_once()

    def test_missing_artifact_searches_validated_fallback_builds(self):
        success = {"name": "Build NytheraLib (artifact)", "status": "completed", "conclusion": "success"}
        api, fetch, fallback, sleep = self.simulate(iter([success]))
        with api, fetch, fallback as search, sleep:
            reuse.reuse("a" * 40, "lib-artifact", Path("."))
        search.assert_called_once()


class PublishedAuthTests(unittest.TestCase):
    def test_published_lookup_sends_gh_token_when_set(self):
        revision = "a" * 40
        suffix = revision[:12]
        captured = {}

        def fake_git(*args):
            if args[0] == "clone":
                checkout = Path(args[-1])
                checkout.mkdir(parents=True, exist_ok=True)
                (checkout / ".SRCINFO").write_text(
                    "pkgbase = nythera-lib-git\n"
                    f"\tpkgver = 0.2.1.r1.g{suffix}\n"
                    "\tsource = lib::git+https://github.com/Nythera-Dev/NytheraLib.git#branch=testing\n"
                    f"\tprovides = nythera-lib=0.2.1.r1.g{suffix}\n"
                    + "".join(f"\tprovides = {plan.module_soname(m)}=1-64\n" for m in plan.MODULES)
                    + "pkgname = nythera-lib-git\n"
                )
                (checkout / "PKGBUILD").write_text("pkgver=0.2.1\npkgrel=1\n")
                return ""
            if args[0] == "ls-remote":
                return f"{'b' * 40}\trefs/heads/testing"
            if args[-1] == "HEAD":
                return "c" * 40
            raise AssertionError(f"Unexpected git {args}")

        class FakeResponse:
            def __enter__(self):
                return self

            def __exit__(self, *_):
                return False

            def read(self):
                return json.dumps({"sha": revision}).encode()

        def fake_urlopen(request, timeout=30):
            captured["url"] = request.full_url
            captured["auth"] = request.get_header("Authorization")
            return FakeResponse()

        with (
            patch.dict(plan.os.environ, {"GH_TOKEN": "test-secret"}),
            patch.object(plan, "git", side_effect=fake_git),
            patch.object(plan, "urlopen", side_effect=fake_urlopen),
        ):
            result = plan.published("lib", "lib")

        self.assertEqual(result["revision"], revision)
        self.assertEqual(captured["auth"], "Bearer test-secret")
        self.assertTrue(captured["url"].endswith(f"/commits/{suffix}"))


if __name__ == "__main__":
    unittest.main()
