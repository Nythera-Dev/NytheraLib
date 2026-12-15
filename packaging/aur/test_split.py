"""Exercise the actual split recipe even on runners without makepkg."""

from pathlib import Path
import re
import tempfile
import unittest
from unittest.mock import patch

import metadata
import plan
import release


HERE = Path(__file__).resolve().parent


class SplitTests(unittest.TestCase):
    def test_output_ownership_and_dependency_pairs(self):
        info = metadata.generate_srcinfo(HERE / "PKGBUILD")
        self.assertEqual(info, (HERE / ".SRCINFO").read_text())
        self.assertEqual(plan.published_outputs(info), [plan.module_package(m) for m in plan.MODULES])
        for broken in (
            info.replace("provides = libnythera_core.so", "provides = libnythera_gui.so"),
            info.replace("depends = libnythera_core.so", "depends = libnythera_gui.so"),
            info.replace("depends = nythera-lib-core=", "depends = nythera-lib-core=99."),
            info.split("pkgname = nythera-lib-filedialogs-git")[0],
        ):
            with self.assertRaises(ValueError):
                plan.published_outputs(broken)

    def test_modules_can_have_independent_soname_majors(self):
        info = metadata.generate_srcinfo(HERE / "PKGBUILD")
        current = re.search(r"provides = (libnythera_metadata_core\.so=(\d+)-64)", info)
        bumped = f"libnythera_metadata_core.so={int(current[2]) + 1}-64"
        independent = info.replace(current[1], bumped)
        self.assertEqual(plan.published_outputs(independent), [plan.module_package(m) for m in plan.MODULES])

        mismatched_pair = independent.replace(f"depends = {bumped}", f"depends = {current[1]}", 1)
        with self.assertRaises(ValueError):
            plan.published_outputs(mismatched_pair)

    def test_checkout_and_aur_have_the_same_module_contracts(self):
        checkout = HERE.parent / "arch/PKGBUILD"
        if not checkout.exists():
            self.skipTest("Only the AUR scripts are checked out")
        # Compare packaging functions, allowing the AUR's versioned virtual names.
        aur = (HERE / "PKGBUILD").read_text().split("_install_module()", 1)[1]
        local = checkout.read_text().split("_install_module()", 1)[1]
        normalized = re.sub(r'provides=\("nythera-lib-[a-z-]+=\$\{pkgver\}" ', 'provides=(', aur)
        self.assertEqual(local, normalized.replace("-git()", "()"))

    def test_files_needs_the_pinned_split_and_every_floor(self):
        library = (HERE / "PKGBUILD").read_text()
        consumer = " ".join(f"'{plan.module_package(m)}>=0.7.0' {plan.module_soname(m)}" for m in plan.MODULES)

        def read(project, revision, path, **kwargs):
            if path.endswith("lib-revision"):
                return "a" * 40
            if path == "VERSION":
                return "0.7.0"
            return consumer if project == "files" else library

        with patch.object(release, "read", side_effect=read), patch.object(release, "ancestor", return_value=True) as ancestor:
            self.assertFalse(release.needs_lib("files", "candidate", "lib"))
            ancestor.return_value = False
            self.assertTrue(release.needs_lib("files", "candidate", "lib"))
            ancestor.return_value = True
            consumer = consumer.replace("core-git>=0.7.0", "core-git>=0.7.0-2", 1)
            self.assertFalse(release.needs_lib("files", "candidate", "lib"))
            consumer = consumer.replace("0.7.0-2", "0.8.0-2")
            self.assertTrue(release.needs_lib("files", "candidate", "lib"))
            consumer = consumer.replace("0.8.0", "0.7.0")
            library = "package() { :; }"
            self.assertTrue(release.needs_lib("files", "candidate", "lib"))

    def test_version_parsing_keeps_release_please_strict(self):
        self.assertEqual(release.semver("0.7.0-12"), release.semver("0.7.0"))
        with self.assertRaises(ValueError):
            release.semver("0.7.0-2", source_only=True)
        for invalid in ("0.7.0-", "0.7.0-2-3", "0.7.0-rc"):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                release.semver(invalid)

    def test_recipe_verification_accepts_full_package_versions(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp)
            (source / "VERSION").write_text("0.7.0\n")
            recipe = source / "packaging/aur/PKGBUILD"
            recipe.parent.mkdir(parents=True)
            recipe.write_text("pkgver=0.7.0\npkgrel=2\n")
            fingerprint = plan.recipe_hash(recipe)
            for version in ("0.7.0", "0.7.0-2"):
                with self.subTest(version=version):
                    plan.verify_recipe(source, fingerprint, version)

            (source / "VERSION").write_text("0.6.0\n")
            with patch.object(plan, "git", side_effect=("104", "a" * 12)):
                plan.verify_recipe(source, fingerprint, "0.6.0.r104.g" + "a" * 12 + "-2")
