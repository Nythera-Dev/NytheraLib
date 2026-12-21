import json
import shutil
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import call, patch

import metadata
import plan


class AurJsonInputTests(unittest.TestCase):
    def test_parses_full_inline_aur_state_without_checking_the_filesystem(self):
        # Complete inline payload from GitHub Actions run 48209125174.
        payload = (
            '{"revision": "a02bac72cbc35f7cf7b626b440b98b30298f9754", '
            '"version": "0.2.1.r104.ga02bac72cbc3", "base_version": "0.2.1", '
            '"pkgrel": 1, "aur": "a611a80602a0f11a6f8ec9958ac486c39095ca22", '
            '"recipe": "35fb3efef77c6c4581df660579ddf48d62a2a98e3324960642d38872562e3b4d"}'
        )
        with patch.object(metadata, "Path", side_effect=AssertionError("inline JSON must not be read as a file")):
            self.assertEqual(metadata._load_aur_json(payload), json.loads(payload))

    def test_reads_aur_state_from_a_file(self):
        state = {"base_version": "0.2.1", "pkgrel": 1}
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "aur-state.json"
            path.write_text(json.dumps(state), encoding="utf-8")
            self.assertEqual(metadata._load_aur_json(str(path)), state)


class ComputePkgrelTests(unittest.TestCase):
    def test_new_or_empty_aur_state_resets_to_one(self):
        self.assertEqual(metadata.compute_pkgrel("0.2.2", "a" * 40, None), 1)
        self.assertEqual(
            metadata.compute_pkgrel("0.2.2", "a" * 40, {"base_version": "0.2.1", "pkgrel": 4, "revision": "b" * 40}),
            1,
        )

    def test_same_version_different_revision_increments_pkgrel(self):
        aur = {"base_version": "0.2.1", "pkgrel": 3, "revision": "b" * 40}
        self.assertEqual(metadata.compute_pkgrel("0.2.1", "a" * 40, aur), 4)

    def test_retry_same_revision_preserves_pkgrel(self):
        rev = "a02bac72cbc35f7cf7b626b440b98b30298f9754"
        self.assertEqual(
            metadata.compute_pkgrel("0.2.1", rev, {"base_version": "0.2.1", "pkgrel": 3, "revision": rev}),
            3,
        )
        # Legacy 12-char sha prefix match
        self.assertEqual(
            metadata.compute_pkgrel("0.2.1", rev, {"base_version": "0.2.1", "pkgrel": 2, "revision": rev[:12]}),
            2,
        )


class MetadataGenerationTests(unittest.TestCase):
    def files_source(self, root, minimum):
        source = root / "source"
        recipe_dir = source / "packaging" / "aur"
        recipe_dir.mkdir(parents=True)
        (source / "VERSION").write_text("0.3.0\n", encoding="utf-8")
        (recipe_dir / "PKGBUILD").write_text(
            "pkgname=nythera-files-git\n"
            "pkgver=0.3.0\n"
            "pkgrel=1\n"
            "arch=(x86_64)\n"
            f"depends=(cairo 'nythera-lib-git>={minimum}' " + " ".join(
                plan.module_soname(name) for name in plan.MODULES
            ) + ")\n"
            "provides=(\"nythera-files=${pkgver}\")\n"
            "source=(nythera-files::git+https://github.com/Nythera-Dev/Nythera-Files.git#branch=testing)\n"
            "sha256sums=(SKIP)\n",
            encoding="utf-8",
        )
        return source

    def test_files_module_sonames_support_independent_majors(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = self.files_source(root, "0.7.0")
            recipe = source / "packaging/aur/PKGBUILD"
            recipe.write_text(recipe.read_text().replace("libnythera_core.so", "libnythera_core.so=3")
                              .replace("libnythera_gui.so", "libnythera_gui.so=7-64"))
            with patch.object(metadata, "git_head_revision", return_value="b" * 40):
                metadata.generate("files", source, root / "output")
                recipe.write_text(recipe.read_text().replace("gui.so=7-64", "gui.so=bad"))
                with self.assertRaisesRegex(ValueError, "missing required gui"):
                    metadata.generate("files", source, root / "output")

    def test_files_uses_full_published_lib_version_and_preserves_stricter_minimum(self):
        for source_min, lib_version, lib_pkgrel, expected in (
            ("0.1.1", "0.5.0-2", 2, "0.5.0-2"),
            ("0.5.0", "0.5.0-2", 2, "0.5.0-2"),
            ("0.5.0-3", "0.5.0-2", 2, "0.5.0-3"),
            ("0.6.0", "0.5.0-2", 2, "0.6.0"),
            ("0.1.1", "0.2.1.r104.ga02bac72cbc3", 4, "0.2.1.r104.ga02bac72cbc3-4"),
        ):
            with self.subTest(source_min=source_min, lib=lib_version), TemporaryDirectory() as tmp:
                root = Path(tmp)
                source = self.files_source(root, source_min)
                lib = {"version": lib_version, "pkgrel": lib_pkgrel,
                       "outputs": ["nythera-lib-git"]}
                with (
                    patch.object(metadata, "git_head_revision", return_value="b" * 40),
                    patch.object(metadata, "published", side_effect=[None, lib]) as published,
                ):
                    result = metadata.generate("files", source, root / "output", from_aur=True)
                self.assertEqual(published.call_args_list, [call("files", "files"), call("lib", "files")])
                dependency = f"nythera-lib-git>={expected}"
                self.assertIn(f"'{dependency}'", Path(result["pkgbuild"]).read_text(encoding="utf-8"))
                dependencies = ["cairo", dependency] + [plan.module_soname(name) for name in plan.MODULES]
                srcinfo = Path(result["srcinfo"]).read_text(encoding="utf-8")
                self.assertEqual(metadata.parse_srcinfo(srcinfo)["depends"], dependencies)
                if shutil.which("makepkg"):
                    self.assertEqual(srcinfo, subprocess.check_output(
                        ["makepkg", "--printsrcinfo"], cwd=root / "output", text=True,
                    ))

    def test_files_rejects_split_lib_before_writing(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = self.files_source(root, "0.7.0")
            legacy = {"version": "0.9.0-1", "pkgrel": 1,
                      "outputs": [plan.module_package(name) for name in plan.MODULES]}
            with (
                patch.object(metadata, "git_head_revision", return_value="b" * 40),
                patch.object(metadata, "published", side_effect=[None, legacy]),
                self.assertRaisesRegex(ValueError, "single nythera-lib-git package must be published"),
            ):
                metadata.generate("files", source, root / "output", from_aur=True)
            self.assertFalse((root / "output" / "PKGBUILD").exists())

    def test_retry_preserves_published_files_minimum_and_pkgrel(self):
        revision = "b" * 40
        state = {"revision": revision, "version": "0.3.0-2", "base_version": "0.3.0", "pkgrel": 2,
                 "lib_minimum": "0.5.1-1"}
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = self.files_source(root, "0.1.1")
            with (
                patch.object(metadata, "git_head_revision", return_value=revision),
                patch.object(metadata, "published", return_value=state) as published,
            ):
                result = metadata.generate("files", source, root / "output", from_aur=True)
            published.assert_called_once_with("files", "files")
            self.assertEqual(result["pkgver"], "0.3.0-2")
            srcinfo = metadata.parse_srcinfo(Path(result["srcinfo"]).read_text(encoding="utf-8"))
            self.assertEqual(srcinfo["depends"], ["cairo", "nythera-lib-git>=0.5.1-1"] + [
                plan.module_soname(name) for name in plan.MODULES
            ])

    def test_rejects_upper_dependency_limit(self):
        with TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            pkgbuild = tmp_path / "PKGBUILD"
            srcinfo = tmp_path / ".SRCINFO"
            pkgbuild.write_text(
                "# Maintainer: Nythera Dev\n"
                f"# nythera-revision: {'a' * 40}\n"
                "pkgname=nythera-files-git\n"
                "pkgver=0.1.2\n"
                "pkgrel=1\n"
                "depends=('nythera-lib-git>=0.1.1' 'nythera-lib-git<0.2.0' libnythera_lib.so)\n"
                "provides=(nythera-files=0.1.2)\n"
                "source=(nythera-files::git+https://github.com/Nythera-Dev/Nythera-Files.git#branch=testing)\n"
                "sha256sums=(SKIP)\n",
                encoding="utf-8",
            )
            srcinfo.write_text(metadata.generate_srcinfo(pkgbuild), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "upper NytheraLib dependency limit"):
                metadata.validate_metadata("files", pkgbuild, srcinfo, "0.1.2", 1, "a" * 40)

    def test_generated_srcinfo_matches_makepkg_on_real_repos(self):
        repos_root = Path(__file__).resolve().parents[3]
        for project, repo_name in (("lib", "nythera-lib"), ("files", "nythera-files")):
            repo_dir = repos_root / repo_name
            if not (repo_dir / "packaging" / "aur" / "PKGBUILD").is_file():
                continue
            with self.subTest(project=project), TemporaryDirectory() as tmp:
                out_dir = Path(tmp)
                prior = {"base_version": "0.0.0", "pkgrel": 9, "revision": "0" * 40}
                with patch.object(metadata, "published", return_value=prior) as published:
                    if project == "lib":
                        result = metadata.generate(project, repo_dir, out_dir, from_aur=True)
                        published.assert_called_once_with("lib", "lib")
                    else:
                        result = metadata.generate(project, repo_dir, out_dir, aur_state=prior)
                        published.assert_not_called()
                self.assertEqual(result["pkgrel"], 1)
                if shutil.which("makepkg"):
                    makepkg_srcinfo = subprocess.check_output(
                        ["makepkg", "--printsrcinfo"],
                        cwd=out_dir,
                        text=True,
                    )
                    self.assertEqual((out_dir / ".SRCINFO").read_text(encoding="utf-8"), makepkg_srcinfo)


class DualFormatPublishedTests(unittest.TestCase):
    def _mock_clone(self, srcinfo_text: str, pkgbuild_text: str, remote_sha: str):
        def fake_git(*args):
            if args[0] == "clone":
                checkout = Path(args[-1])
                (checkout / ".SRCINFO").write_text(srcinfo_text, encoding="utf-8")
                (checkout / "PKGBUILD").write_text(pkgbuild_text, encoding="utf-8")
                return ""
            if args[0] == "ls-remote":
                return f"{remote_sha}\trefs/heads/testing"
            if args[0] == "-C" and args[2] == "rev-parse":
                return "9" * 40
            raise AssertionError(f"Unexpected git call: {args}")

        return fake_git

    def test_parses_new_version_pkgrel_and_revision_comment(self):
        sha = "a" * 40
        srcinfo = (
            "pkgbase = nythera-lib-git\n"
            "\tpkgver = 0.2.2\n"
            "\tpkgrel = 3\n"
            "\tsource = nythera-lib::git+https://github.com/Nythera-Dev/NytheraLib.git#branch=testing\n"
            "\tprovides = nythera-lib=0.2.2\n"
            + "".join(f"\tprovides = {plan.module_soname(m)}=1-64\n" for m in plan.MODULES)
            + "pkgname = nythera-lib-git\n"
        )
        pkgbuild = f"# Maintainer: Nythera Dev\n# nythera-revision: {sha}\n"
        with patch.object(plan, "git", side_effect=self._mock_clone(srcinfo, pkgbuild, sha)):
            state = plan.published("lib", "lib")
        self.assertEqual(state["revision"], sha)
        self.assertEqual(state["base_version"], "0.2.2")
        self.assertEqual(state["pkgrel"], 3)
        self.assertEqual(state["version"], "0.2.2-3")

    def test_parses_legacy_r_g_pkgver(self):
        sha = "a02bac72cbc35f7cf7b626b440b98b30298f9754"
        srcinfo = (
            "pkgbase = nythera-lib-git\n"
            f"\tpkgver = 0.2.1.r104.g{sha[:12]}\n"
            "\tpkgrel = 1\n"
            "\tsource = nythera-lib::git+https://github.com/Nythera-Dev/NytheraLib.git#branch=testing\n"
            f"\tprovides = nythera-lib=0.2.1.r104.g{sha[:12]}\n"
            + "".join(f"\tprovides = {plan.module_soname(m)}=1-64\n" for m in plan.MODULES)
            + "pkgname = nythera-lib-git\n"
        )
        with patch.object(plan, "git", side_effect=self._mock_clone(srcinfo, "", sha)):
            state = plan.published("lib", "lib")
        self.assertEqual(state["revision"], sha)
        self.assertEqual(state["base_version"], "0.2.1")
        self.assertEqual(state["pkgrel"], 1)

    def test_reads_files_minimum_from_published_srcinfo(self):
        sha = "b" * 40
        srcinfo = (
            "pkgbase = nythera-files-git\n"
            "\tpkgver = 0.3.0\n"
            "\tpkgrel = 2\n"
            "\tdepends = nythera-lib-git>=0.5.0-1\n"
            "\tdepends = libnythera_lib.so\n"
            "\tsource = nythera-files::git+https://github.com/Nythera-Dev/Nythera-Files.git#branch=testing\n"
            "pkgname = nythera-files-git\n"
        )
        recipe = f"# nythera-revision: {sha}\n"
        with patch.object(plan, "git", side_effect=self._mock_clone(srcinfo, recipe, sha)):
            state = plan.published("files", "files")
        self.assertEqual(state["lib_minimum"], "0.5.0-1")


class VersionTransitionTests(unittest.TestCase):
    LIB_AUR = {
        "revision": "a02bac72cbc35f7cf7b626b440b98b30298f9754",
        "version": "0.2.1.r104.ga02bac72cbc3",
        "base_version": "0.2.1",
        "pkgrel": 1,
    }
    FILES_AUR = {
        "revision": "0e12e1acc22671aafe353501947a6010ca9c65a1",
        "version": "0.1.2.r129.g0e12e1acc226",
        "base_version": "0.1.2",
        "pkgrel": 1,
    }

    def test_alpm_vercmp_matches_system_vercmp(self):
        cases = [
            ("0.2.1-1", "0.2.1.r104.ga02bac72cbc3-1", -1),
            ("0.2.1-2", "0.2.1.r104.ga02bac72cbc3-1", -1),
            ("0.2.2-1", "0.2.1.r104.ga02bac72cbc3-1", 1),
            ("0.1.2-2", "0.1.2.r129.g0e12e1acc226-1", -1),
            ("0.1.3-1", "0.1.2.r129.g0e12e1acc226-1", 1),
            ("0.2.0-1", "0.1.2.r129.g0e12e1acc226-1", 1),
            ("0.2.2-2", "0.2.2-1", 1),
            ("0.2.2-1", "0.2.2-1", 0),
        ]
        vercmp_bin = shutil.which("vercmp")
        for a, b, expected in cases:
            with self.subTest(a=a, b=b):
                self.assertEqual(metadata._alpm_vercmp(a, b), expected)
                if vercmp_bin:
                    sys_res = int(subprocess.check_output([vercmp_bin, a, b], text=True).strip())
                    self.assertEqual(sys_res, expected)

    def test_blocks_legacy_to_new_format_without_version_bump(self):
        with self.assertRaisesRegex(ValueError, "cannot switch from legacy AUR version"):
            metadata.validate_version_transition("lib", "0.2.1", 1, self.LIB_AUR["revision"], self.LIB_AUR)
        with self.assertRaisesRegex(ValueError, "cannot switch from legacy AUR version"):
            metadata.validate_version_transition("lib", "0.2.1", 2, "b" * 40, self.LIB_AUR)
        with self.assertRaisesRegex(ValueError, "cannot switch from legacy AUR version"):
            metadata.validate_version_transition("files", "0.1.2", 2, "c" * 40, self.FILES_AUR)

    def test_allows_legacy_to_new_format_when_version_advances(self):
        metadata.validate_version_transition("lib", "0.2.2", 1, "b" * 40, self.LIB_AUR)
        metadata.validate_version_transition("files", "0.1.3", 1, "c" * 40, self.FILES_AUR)
        metadata.validate_version_transition("files", "0.2.0", 1, "c" * 40, self.FILES_AUR)

    def test_new_format_pkgrel_bump_and_same_revision_retry(self):
        new_aur = {"revision": "b" * 40, "version": "0.2.2-1", "base_version": "0.2.2", "pkgrel": 1}
        # Retry of exact same revision at 0.2.2-1 is allowed
        metadata.validate_version_transition("lib", "0.2.2", 1, "b" * 40, new_aur)
        # Different revision at same VERSION without pkgrel bump is blocked
        with self.assertRaisesRegex(ValueError, "not newer than published AUR version"):
            metadata.validate_version_transition("lib", "0.2.2", 1, "c" * 40, new_aur)
        # Normal pkgrel bump (0.2.2-2) for a different revision is allowed
        metadata.validate_version_transition("lib", "0.2.2", 2, "c" * 40, new_aur)

    def test_generate_blocks_downgrade_before_writing_files(self):
        with TemporaryDirectory() as tmp:
            lib_dir = Path(tmp) / "source"
            lib_dir.mkdir()
            (lib_dir / "VERSION").write_text(self.LIB_AUR["base_version"], encoding="utf-8")
            out_dir = Path(tmp) / "output"
            with (
                patch.object(metadata, "git_head_revision", return_value=self.LIB_AUR["revision"]),
                self.assertRaisesRegex(ValueError, "cannot switch from legacy AUR version"),
            ):
                metadata.generate("lib", lib_dir, out_dir, aur_state=self.LIB_AUR)
            self.assertFalse((out_dir / "PKGBUILD").exists())
            self.assertFalse((out_dir / ".SRCINFO").exists())


if __name__ == "__main__":
    unittest.main()
