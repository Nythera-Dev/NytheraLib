import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import call, patch
from zipfile import ZipFile

import handoff
import release


class HandoffTests(unittest.TestCase):
    def setUp(self):
        self.revision = "a" * 40
        self.library = "b" * 40
        self.previous = "c" * 40
        self.version = f"0.1.1.r42.g{self.revision[:12]}"
        self.recipe = f"pkgver={self.version}\npkgrel=1\n"
        self.srcinfo = (
            f"pkgver = {self.version}\n"
            "source = nythera-files::git+https://github.com/Nythera-Dev/Nythera-Files.git#branch=testing\n"
        )
        self.record = {
            "project": "files", "sha": self.revision, "previous": self.previous, "lib": self.library,
            "run": 42, "artifact": 123, "aur": {"lib": {"revision": self.library}, "files": None},
        }
        self.name = handoff.artifact_prefix("files", self.revision, self.library) + "1"
        self.contents = {
            f"nythera-files-git-{self.version}-1-x86_64.pkg.tar.zst": b"validated package",
            "metadata/files/PKGBUILD": self.recipe,
            "metadata/files/.SRCINFO": self.srcinfo,
        }
        self.archive = self.make_archive()
        self.artifact = {
            "id": self.record["artifact"], "name": self.name, "expired": False, "digest": self.record["digest"],
            "workflow_run": {"id": self.record["run"], "head_repository_id": 1, "repository_id": 1},
        }
        self.run = {
            "path": ".github/workflows/orchestrate-release.yml", "head_branch": "dev", "event": "workflow_dispatch",
        }

    def make_archive(self):
        archive = io.BytesIO()
        with ZipFile(archive, "w") as bundle:
            for name, contents in self.contents.items():
                bundle.writestr(name, contents)
        self.record["digest"] = f"sha256:{hashlib.sha256(archive.getvalue()).hexdigest()}"
        archive.seek(0)
        return archive

    def restore(self, destination):
        with (
            patch.dict(handoff.os.environ, GITHUB_BEFORE=self.previous),
            patch.object(handoff, "git", return_value=self.revision),
            patch.object(handoff, "query", side_effect=[self.artifact, self.run]),
            patch.object(handoff, "request", return_value=self.archive) as download,
            patch.object(handoff, "verify_recipe") as verify,
        ):
            handoff.restore(self.record, "files", Path("source"), destination)
        download.assert_called_once_with(handoff.LIB, "/actions/artifacts/123/zip")
        verify.assert_called_once_with(Path("source"), handoff.recipe_hash(destination / "files/PKGBUILD"), self.version)

    def test_retained_archive_supplies_files_changelog_metadata(self):
        with tempfile.TemporaryDirectory() as root:
            dest = Path(root, "aur-metadata")
            self.restore(dest)
            # This is the same path and field used by the Files testing changelog job.
            self.assertIn(f"pkgver={self.version}", (dest / "files/PKGBUILD").read_text().splitlines())
            self.assertEqual((dest / "files/.SRCINFO").read_text(), self.srcinfo)

    def test_missing_marker_leaves_an_ordinary_push_on_its_normal_path(self):
        with patch.object(handoff, "git", return_value="") as git:
            self.assertIsNone(handoff.find("pipeline", "files", self.revision, self.previous))
        git.assert_called_once_with("-C", "pipeline", "ls-remote", "--refs", "origin",
                                    f"refs/tags/aur-validation/files/{self.revision}")

    def test_marker_for_another_parent_blocks_instead_of_falling_back(self):
        steps = ["visible", "", "tag header\n\n" + json.dumps(self.record)]
        with (
            patch.object(handoff, "git", side_effect=steps),
            self.assertRaisesRegex(ValueError, "does not match this testing promotion"),
        ):
            handoff.find("pipeline", "files", self.revision, "d" * 40)

    def test_bad_digest_stops_before_extracting_metadata(self):
        self.archive = io.BytesIO(b"different archive")
        with tempfile.TemporaryDirectory() as root:
            dest = Path(root, "metadata")
            with self.assertRaisesRegex(ValueError, "checksum differs"):
                self.restore(dest)
            self.assertFalse(dest.exists())

    def test_wrong_artifact_revision_or_producer_does_not_download(self):
        for wrong in [{"name": self.name.replace(self.revision, "d" * 40)}, {"expired": True},
                      {"workflow_run": {"id": 99, "head_repository_id": 1, "repository_id": 1}}]:
            with self.subTest(wrong=wrong), tempfile.TemporaryDirectory() as root:
                original = self.artifact
                self.artifact = original | wrong
                try:
                    with self.assertRaisesRegex(ValueError, "does not match the retained release validation"):
                        self.restore(Path(root, "metadata"))
                finally:
                    self.artifact = original

    def test_promotion_retry_keeps_original_artifact_instead_of_selecting_new_output(self):
        tag = f"refs/tags/aur-validation/files/{self.revision}"
        replies = [[{"ref": tag, "object": {"sha": "tag-sha"}}], {"message": json.dumps(self.record)}, self.artifact]
        promotion = {"sha": self.revision, "previous": self.previous}
        with patch.object(release, "api", side_effect=replies) as api, patch.object(release, "git", return_value=f"tag-sha\t{tag}"):
            record = release.register_handoff("files", promotion, self.library, self.record["aur"], retry=True)
        self.assertEqual(record, self.record)
        self.assertEqual(api.call_args_list, [
            call("lib", tag.replace("refs/", "git/matching-refs/", 1)),
            call("lib", "git/tags/tag-sha"),
            call("lib", "actions/artifacts/123"),
        ])

    def test_promotion_registers_artifact_from_current_run_before_testing_push(self):
        tag = f"refs/tags/aur-validation/files/{self.revision}"
        unrelated = self.artifact | {"name": self.name.replace(self.revision, "d" * 40)}
        replies = [[], {"artifacts": [unrelated, self.artifact]}, {"sha": "tag-sha"}, {}, self.artifact]
        promotion = {"sha": self.revision, "previous": self.previous}
        with (
            patch.dict(release.os.environ, GITHUB_SHA="f" * 40, GITHUB_RUN_ID="42"),
            patch.object(release, "api", side_effect=replies) as api,
            patch.object(release, "git", return_value=f"tag-sha\t{tag}"),
        ):
            self.assertEqual(release.register_handoff("files", promotion, self.library, self.record["aur"]), self.record)
        self.assertEqual(api.call_args_list[1], call("lib", "actions/runs/42/artifacts?per_page=100"))
        self.assertEqual(json.loads(api.call_args_list[2].args[-1]["message"]), self.record)
        self.assertEqual(api.call_args_list[3], call("lib", "git/refs", "POST", {"ref": tag, "sha": "tag-sha"}))

    def test_retry_does_not_bind_new_validation_to_an_unmarked_testing_push(self):
        promotion = {"sha": self.revision, "previous": self.previous}
        with (
            patch.object(release, "api", return_value=[]) as api,
            self.assertRaisesRegex(ValueError, "testing was promoted without a retained validation handoff"),
        ):
            release.register_handoff("files", promotion, self.library, self.record["aur"], retry=True)
        api.assert_called_once()
