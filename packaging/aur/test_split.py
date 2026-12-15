"""Exercise the actual split recipe even on runners without makepkg."""

from pathlib import Path
import re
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
            info.split("pkgname = nythera-lib-filedialogs-git")[0],
        ):
            with self.assertRaises(ValueError):
                plan.published_outputs(broken)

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
            consumer = consumer.replace("core-git>=0.7.0", "core-git>=0.8.0", 1)
            self.assertTrue(release.needs_lib("files", "candidate", "lib"))
            consumer = consumer.replace("0.8.0", "0.7.0")
            library = "package() { :; }"
            self.assertTrue(release.needs_lib("files", "candidate", "lib"))
