"""Exercise the actual Lib recipe even on runners without makepkg."""

from pathlib import Path
import re
import tempfile
import unittest
from unittest.mock import patch

import metadata
import plan
import release


HERE = Path(__file__).resolve().parent


class PackageTests(unittest.TestCase):
    def test_single_output_provides_all_module_sonames(self):
        info = metadata.generate_srcinfo(HERE / "PKGBUILD")
        self.assertEqual(info, (HERE / ".SRCINFO").read_text())
        self.assertEqual(plan.published_outputs(info), ["nythera-lib-git"])
        for broken in (
            info.replace("provides = libnythera_core.so", "provides = libnythera_gui.so"),
            info.replace("depends = glibc", "depends = libnythera_core.so"),
            info.replace("provides = nythera-lib=", "provides = nythera-lib=99."),
            info + "pkgname = nythera-lib-filedialogs-git\n",
        ):
            with self.assertRaises(ValueError):
                plan.published_outputs(broken)

    def test_previous_split_baseline_requires_consistent_dependency_pairs(self):
        info = "pkgbase = nythera-lib-git\n\tpkgver = 0.9.0\n"
        for module in plan.MODULES:
            info += (
                f"pkgname = {plan.module_package(module)}\n"
                f"\tprovides = nythera-lib-{module}=0.9.0\n"
                f"\tprovides = {plan.module_soname(module)}=1-64\n"
            )
        info += "\tdepends = nythera-lib-core=0.9.0\n\tdepends = libnythera_core.so=1-64\n"
        self.assertCountEqual(plan.published_outputs(info), [plan.module_package(m) for m in plan.MODULES])
        for broken in (
            info.replace("depends = libnythera_core.so=1", "depends = libnythera_core.so=2"),
            info.replace("depends = nythera-lib-core=0.9.0", "depends = nythera-lib-core=0.7.0"),
            info.split("pkgname = nythera-lib-filedialogs-git")[0],
        ):
            with self.assertRaises(ValueError):
                plan.published_outputs(broken)

    def test_modules_can_have_independent_soname_majors(self):
        info = metadata.generate_srcinfo(HERE / "PKGBUILD")
        current = re.search(r"provides = (libnythera_metadata_core\.so=(\d+)-64)", info)
        bumped = f"libnythera_metadata_core.so={int(current[2]) + 1}-64"
        independent = info.replace(current[1], bumped)
        self.assertEqual(plan.published_outputs(independent), ["nythera-lib-git"])

    def test_checkout_and_aur_have_the_same_module_contracts(self):
        checkout = HERE.parent / "arch/PKGBUILD"
        if not checkout.exists():
            self.skipTest("Only the AUR scripts are checked out")
        aur = (HERE / "PKGBUILD").read_text()
        local = checkout.read_text()
        for recipe in (aur, local):
            self.assertIn("package() {", recipe)
            self.assertNotIn("--tags", recipe)
        self.assertEqual(aur.split("package() {")[1], local.split("package() {")[1])
        self.assertEqual(aur.split("\ndepends=(")[1].split("provides=(")[0],
                         local.split("\ndepends=(")[1].split("provides=(")[0])
        sonames = r"libnythera_\w+\.so=\d+-64"
        self.assertCountEqual(re.findall(sonames, aur), re.findall(sonames, local))

    def test_files_needs_the_pinned_library_and_package_floor(self):
        library = (HERE / "PKGBUILD").read_text()
        consumer = "'nythera-lib-git>=0.7.0' " + " ".join(plan.module_soname(m) for m in plan.MODULES)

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
            consumer = consumer.replace("lib-git>=0.7.0", "lib-git>=0.7.0-2", 1)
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
