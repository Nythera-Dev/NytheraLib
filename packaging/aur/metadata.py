#!/usr/bin/env python3
"""Generate and validate lightweight AUR PKGBUILD and .SRCINFO metadata."""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any

from plan import MODULES, PACKAGES, module_package, module_soname, published, published_outputs

REVISION_COMMENT_RE = re.compile(r"^#\s*nythera-revision:\s*([0-9a-f]{7,40})\s*$", re.MULTILINE)
LEGACY_GIT_SHA_RE = re.compile(r"\.g([0-9a-f]{7,40})$")
LEGACY_PKGVER_RE = re.compile(r"^(\d+\.\d+\.\d+)\.r\d+\.g[0-9a-f]{7,40}(?:-\d+)?$")
UPPER_LIB_LIMIT_RE = re.compile(r"^nythera-lib(?:-git)?<")


def _rpmvercmp(a: str, b: str) -> int:
    """Compare two version/release segments using libalpm's rpmvercmp rules."""
    if a == b:
        return 0
    i, j = 0, 0
    la, lb = len(a), len(b)
    while i < la and j < lb:
        while i < la and not a[i].isalnum():
            i += 1
        while j < lb and not b[j].isalnum():
            j += 1
        if i == la or j == lb:
            break
        is_num = a[i].isdigit()
        if is_num != b[j].isdigit():
            return 1 if is_num else -1
        start_i, start_j = i, j
        if is_num:
            while i < la and a[i].isdigit():
                i += 1
            while j < lb and b[j].isdigit():
                j += 1
            seg_a = a[start_i:i].lstrip("0")
            seg_b = b[start_j:j].lstrip("0")
            if len(seg_a) != len(seg_b):
                return 1 if len(seg_a) > len(seg_b) else -1
        else:
            while i < la and a[i].isalpha():
                i += 1
            while j < lb and b[j].isalpha():
                j += 1
            seg_a = a[start_i:i]
            seg_b = b[start_j:j]
        if seg_a != seg_b:
            return 1 if seg_a > seg_b else -1
    if i == la and j == lb:
        return 0
    if (i == la and not a[i - 1:i].isalnum()) or (i < la and not a[i].isalnum()):
        # Trailing separator check matches libalpm's non-alnum suffix handling
        pass
    if i == la:
        return -1 if j < lb else 0
    return 1


def _split_evr(full: str) -> tuple[str, str, str | None]:
    epoch = "0"
    rest = full
    if ":" in rest:
        epoch, rest = rest.split(":", 1)
    if "-" in rest:
        ver, rel = rest.rsplit("-", 1)
    else:
        ver, rel = rest, None
    return epoch, ver, rel


def _alpm_vercmp(a: str, b: str) -> int:
    """Pure-Python fallback matching Arch's vercmp(8) / alpm_pkg_vercmp."""
    if a == b:
        return 0
    ea, va, ra = _split_evr(a)
    eb, vb, rb = _split_evr(b)
    rc = _rpmvercmp(ea, eb)
    if rc != 0:
        return rc
    rc = _rpmvercmp(va, vb)
    if rc != 0:
        return rc
    if ra is None or rb is None:
        return 0
    return _rpmvercmp(ra, rb)


def vercmp(a: str, b: str) -> int:
    """Compare two Arch package versions using vercmp(8) when available, else _alpm_vercmp."""
    if vercmp_bin := shutil.which("vercmp"):
        out = subprocess.check_output([vercmp_bin, a, b], text=True).strip()
        return int(out)
    return _alpm_vercmp(a, b)


def _same_revision(published_rev: str, revision: str) -> bool:
    pub = published_rev.strip().lower()
    rev = revision.strip().lower()
    return bool(pub) and (pub == rev or rev.startswith(pub) or pub.startswith(rev))


def validate_version_transition(
    project: str,
    version: str,
    pkgrel: int,
    revision: str,
    aur_state: dict[str, Any] | None,
) -> None:
    """Ensure the proposed pkgver-pkgrel advances monotonically over published AUR state."""
    if not aur_state:
        return
    published_raw = str(aur_state.get("version") or "").strip()
    if not published_raw:
        return

    published_pkgrel = int(aur_state.get("pkgrel") or 1)
    published_full = published_raw if re.search(r"-\d+$", published_raw) else f"{published_raw}-{published_pkgrel}"
    proposed_full = f"{version}-{pkgrel}"

    base_version = str(aur_state.get("base_version") or "").strip()
    if not base_version:
        if legacy_match := LEGACY_PKGVER_RE.match(published_raw):
            base_version = legacy_match.group(1)
        else:
            base_version = published_raw.split("-", 1)[0]

    if LEGACY_PKGVER_RE.match(published_raw):
        if vercmp(version, base_version) <= 0 or vercmp(proposed_full, published_full) <= 0:
            raise ValueError(
                f"{PACKAGES[project]} cannot switch from legacy AUR version '{published_full}' to "
                f"'{proposed_full}': app VERSION must advance beyond '{base_version}' so vercmp > 0"
            )
        return

    cmp_result = vercmp(proposed_full, published_full)
    published_rev = str(aur_state.get("revision") or aur_state.get("sha") or "")
    if cmp_result == 0 and _same_revision(published_rev, revision):
        return
    if cmp_result <= 0:
        raise ValueError(
            f"{PACKAGES[project]} proposed version '{proposed_full}' is not newer than "
            f"published AUR version '{published_full}' (vercmp={cmp_result})"
        )


def compute_pkgrel(version: str, revision: str, aur_state: dict[str, Any] | None) -> int:
    """Compute AUR pkgrel for (version, revision) against currently published AUR state.

    - New version (or no prior AUR state): reset to 1.
    - Same version and same revision (retry): keep existing pkgrel.
    - Same version and different revision: increment pkgrel by 1.
    """
    if not aur_state:
        return 1

    base_version = str(aur_state.get("base_version") or "").strip()
    if base_version != version:
        return 1

    try:
        current_pkgrel = int(aur_state.get("pkgrel") or 0)
    except (TypeError, ValueError):
        current_pkgrel = 0
    if current_pkgrel < 1:
        return 1

    published_rev = str(aur_state.get("revision") or aur_state.get("sha") or "").strip().lower()
    target_rev = revision.strip().lower()
    if published_rev and (
        published_rev == target_rev
        or target_rev.startswith(published_rev)
        or published_rev.startswith(target_rev)
    ):
        return current_pkgrel

    return current_pkgrel + 1


def render_pkgbuild(template_text: str, version: str, pkgrel: int, revision: str) -> str:
    """Render PKGBUILD with pinned pkgver, pkgrel, and # nythera-revision comment."""
    lines = template_text.splitlines()
    out: list[str] = []
    saw_revision = False
    saw_pkgver = False
    saw_pkgrel = False
    inserted_after_maintainer = False

    for line in lines:
        if REVISION_COMMENT_RE.match(line):
            if not saw_revision:
                out.append(f"# nythera-revision: {revision}")
                saw_revision = True
            continue
        if line.startswith("pkgver="):
            out.append(f"pkgver={version}")
            saw_pkgver = True
            continue
        if line.startswith("pkgrel="):
            out.append(f"pkgrel={pkgrel}")
            saw_pkgrel = True
            continue
        out.append(line)
        if line.startswith("# Maintainer:") and not saw_revision and not inserted_after_maintainer:
            out.append(f"# nythera-revision: {revision}")
            saw_revision = True
            inserted_after_maintainer = True

    if not saw_revision:
        out.insert(0, f"# nythera-revision: {revision}")
    if not saw_pkgver:
        raise ValueError("PKGBUILD template is missing pkgver=")
    if not saw_pkgrel:
        raise ValueError("PKGBUILD template is missing pkgrel=")

    return "\n".join(out) + "\n"


def generate_srcinfo(pkgbuild_path: Path) -> str:
    """Evaluate metadata assignments without requiring makepkg or network access.

    Like makepkg, read package-specific assignments from package functions without
    running the packaging functions themselves.
    """
    bash_script = r"""
set -e
source "$1"
_global_keys=(pkgdesc pkgver pkgrel epoch url install changelog arch groups license checkdepends
              makedepends depends optdepends provides conflicts replaces noextract options backup
              source validpgpkeys md5sums sha1sums sha224sums sha256sums sha384sums sha512sums b2sums)
_package_keys=(pkgdesc url install changelog arch groups license checkdepends depends optdepends
               provides conflicts replaces options backup)
_emit() {
  local _key=$1 _value
  local -a _values=()
  if ! declare -p "$_key" >/dev/null 2>&1; then return; fi
  eval '_values=("${'"$_key"'[@]}")'
  for _value in "${_values[@]}"; do
    if [[ -n $_value ]]; then printf '%s\x1f%s\x1e' "$_key" "$_value"; fi
  done
}
printf 'pkgbase\x1f%s\x1e' "${pkgbase:-${pkgname[0]}}"
for _key in "${_global_keys[@]}"; do _emit "$_key"; done
for _package in "${pkgname[@]}"; do
  (
    printf 'pkgname\x1f%s\x1e' "$_package"
    declare -A _seen=()
    _function=$(declare -f "package_$_package" || declare -f package || true)
    while IFS= read -r _line; do
      if [[ $_line =~ ^[[:space:]]*([a-z0-9_]+)(\+?=) ]]; then
        _name=${BASH_REMATCH[1]}
        for _key in "${_package_keys[@]}"; do
          if [[ $_name == "$_key" ]]; then
            eval "$_line"
            _seen[$_key]=1
            break
          fi
        done
      fi
    done <<< "$_function"
    for _key in "${_package_keys[@]}"; do
      if [[ ${_seen[$_key]+yes} ]]; then _emit "$_key"; fi
    done
  )
done
"""
    result = subprocess.run(
        ["env", "-i", "PATH=/usr/bin:/bin", "bash", "--noprofile", "--norc", "-c", bash_script, "bash", str(pkgbuild_path.resolve())],
        capture_output=True,
        check=True,
    )
    lines: list[str] = []
    for record in result.stdout.split(b"\x1e"):
        if not record:
            continue
        key, value = record.decode("utf-8").split("\x1f", 1)
        if key == "pkgname":
            lines.append("")
        prefix = "" if key in ("pkgbase", "pkgname") else "\t"
        lines.append(f"{prefix}{key} = {value}")
    if not lines or not lines[0].startswith("pkgbase = "):
        raise ValueError(f"PKGBUILD {pkgbuild_path} did not define pkgname")
    return "\n".join(lines) + "\n"


def parse_srcinfo(text: str) -> dict[str, list[str]]:
    """Parse key/value pairs from a .SRCINFO document."""
    parsed: dict[str, list[str]] = {}
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, val = line.split("=", 1)
        parsed.setdefault(key.strip(), []).append(val.strip())
    return parsed


def validate_metadata(
    project: str,
    pkgbuild_path: Path,
    srcinfo_path: Path,
    expected_version: str,
    expected_pkgrel: int,
    expected_revision: str,
) -> None:
    """Validate generated PKGBUILD and .SRCINFO against Nythera AUR invariants."""
    subprocess.run(["bash", "-n", str(pkgbuild_path)], check=True, capture_output=True, text=True)

    pkgbuild_text = pkgbuild_path.read_text(encoding="utf-8")
    if "pkgver()" in pkgbuild_text:
        raise ValueError(f"{pkgbuild_path} must not define a pkgver() function")
    if "%%.r*" in pkgbuild_text:
        raise ValueError(f"{pkgbuild_path} must not strip .r* from pkgver")

    rev_match = REVISION_COMMENT_RE.search(pkgbuild_text)
    if not rev_match or rev_match.group(1) != expected_revision:
        raise ValueError(f"{pkgbuild_path} missing expected '# nythera-revision: {expected_revision}'")

    info = srcinfo_path.read_text(encoding="utf-8")
    srcinfo = parse_srcinfo(info)
    expected_pkgname = PACKAGES[project]
    if srcinfo.get("pkgbase") != [expected_pkgname]:
        raise ValueError(f"{srcinfo_path} pkgbase mismatch for {project}")
    expected_names = [module_package(name) for name in MODULES] if project == "lib" else [expected_pkgname]
    if srcinfo.get("pkgname") != expected_names:
        raise ValueError(f"{srcinfo_path} pkgname mismatch for {project}")
    if srcinfo.get("pkgver") != [expected_version]:
        raise ValueError(f"{srcinfo_path} pkgver {srcinfo.get('pkgver')} != {expected_version}")
    if srcinfo.get("pkgrel") != [str(expected_pkgrel)]:
        raise ValueError(f"{srcinfo_path} pkgrel {srcinfo.get('pkgrel')} != {expected_pkgrel}")

    sources = srcinfo.get("source", [])
    if not any(item.endswith("#branch=testing") for item in sources):
        raise ValueError(f"{srcinfo_path} source must track #branch=testing: {sources}")
    if srcinfo.get("sha256sums") != ["SKIP"]:
        raise ValueError(f"{srcinfo_path} sha256sums must be ['SKIP']: {srcinfo.get('sha256sums')}")

    for dep in srcinfo.get("depends", []):
        if UPPER_LIB_LIMIT_RE.match(dep) or re.match(r"^nythera-lib-[a-z0-9-]+<", dep):
            raise ValueError(f"{srcinfo_path} must not contain upper NytheraLib dependency limit: {dep}")

    if project == "lib":
        published_outputs(info)
    elif project == "files":
        provides = srcinfo.get("provides", [])
        if f"nythera-files={expected_version}" not in provides:
            raise ValueError(f"{srcinfo_path} missing expected files provides: {provides}")
        depends = srcinfo.get("depends", [])
        for name in MODULES:
            if not any(dep.startswith(f"{module_package(name)}>=") for dep in depends) or not any(
                re.fullmatch(rf"{re.escape(module_soname(name))}(?:=\d+(?:-64)?)?", dep) for dep in depends
            ):
                raise ValueError(f"{srcinfo_path} missing required {name} minimum/SONAME depends: {depends}")
        if "cairo" not in depends:
            raise ValueError(f"{srcinfo_path} missing cairo dependency")


def git_head_revision(source_dir: Path) -> str:
    """Resolve the full 40-char commit SHA of source_dir HEAD."""
    return subprocess.check_output(
        ["git", "-C", str(source_dir), "rev-parse", "--verify", "HEAD"],
        text=True,
    ).strip()


def generate(
    project: str,
    source_dir: Path,
    output_dir: Path,
    aur_state: dict[str, Any] | None = None,
    *,
    from_aur: bool = False,
) -> dict[str, Any]:
    """Generate and validate PKGBUILD and .SRCINFO in output_dir from source_dir."""
    if project not in PACKAGES:
        raise ValueError(f"Unsupported AUR project: {project}")

    version = (source_dir / "VERSION").read_text(encoding="utf-8").strip()
    revision = git_head_revision(source_dir)
    if from_aur:
        aur_state = published(project, project)
    pkgrel = compute_pkgrel(version, revision, aur_state)
    validate_version_transition(project, version, pkgrel, revision, aur_state)

    template_path = source_dir / "packaging" / "aur" / "PKGBUILD"
    pkgbuild_text = render_pkgbuild(template_path.read_text(encoding="utf-8"), version, pkgrel, revision)

    if project == "files" and from_aur:
        # Pin each module to the published Lib version, preserving stricter
        # template floors and the exact floors on a retry of the same revision.
        patterns = {
            name: re.compile(rf"""(['"]){re.escape(module_package(name))}>=(?P<version>[^'"\s]+)\1""")
            for name in MODULES
        }
        matches = {name: list(pattern.finditer(pkgbuild_text)) for name, pattern in patterns.items()}
        if any(len(found) != 1 for found in matches.values()):
            raise ValueError(f"{template_path} must define one quoted minimum for each Lib module")
        retry = bool(aur_state and _same_revision(str(aur_state.get("revision") or ""), revision))
        if retry:
            bounds = aur_state.get("lib_minimums") or {
                name: aur_state.get("lib_minimum") for name in MODULES
            }
        else:
            lib = published("lib", "files")
            if not lib or set(lib.get("outputs", [])) != {module_package(name) for name in MODULES}:
                raise ValueError("Modular NytheraLib must be published before Files")
            bound = lib["version"]
            if _split_evr(bound)[2] is None:
                bound = f"{bound}-{lib['pkgrel']}"
            bounds = {name: bound for name in MODULES}
        replacements = []
        for name, found in matches.items():
            match = found[0]
            bound = bounds.get(name)
            if not isinstance(bound, str) or not re.fullmatch(r"[a-zA-Z0-9._+:-]+", bound):
                raise ValueError(f"Published Files metadata has invalid {name} minimum: {bound!r}")
            if not retry and vercmp(match["version"], bound) > 0:
                bound = match["version"]
            replacements.append((*match.span("version"), bound))
        for start, end, bound in sorted(replacements, reverse=True):
            pkgbuild_text = pkgbuild_text[:start] + bound + pkgbuild_text[end:]

    output_dir.mkdir(parents=True, exist_ok=True)
    pkgbuild_out = output_dir / "PKGBUILD"
    srcinfo_out = output_dir / ".SRCINFO"

    pkgbuild_out.write_text(pkgbuild_text, encoding="utf-8")
    srcinfo_text = generate_srcinfo(pkgbuild_out)
    srcinfo_out.write_text(srcinfo_text, encoding="utf-8")

    validate_metadata(project, pkgbuild_out, srcinfo_out, version, pkgrel, revision)

    return {
        "project": project,
        "pkgbase": PACKAGES[project],
        "packages": parse_srcinfo(srcinfo_text)["pkgname"],
        "version": version,
        "pkgrel": pkgrel,
        "pkgver": f"{version}-{pkgrel}",
        "revision": revision,
        "pkgbuild": str(pkgbuild_out),
        "srcinfo": str(srcinfo_out),
    }


def _load_aur_json(raw: str | None) -> dict[str, Any] | None:
    if not raw:
        return None
    stripped = raw.strip()
    if not stripped or stripped == "null":
        return None
    try:
        data = json.loads(stripped)
    except json.JSONDecodeError:
        candidate = Path(stripped)
        if not candidate.is_file():
            raise
        data = json.loads(candidate.read_text(encoding="utf-8"))
    return data if isinstance(data, dict) else None


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate lightweight AUR PKGBUILD and .SRCINFO.")
    subparsers = parser.add_subparsers(dest="command", required=True)

    gen_parser = subparsers.add_parser("generate", help="Generate PKGBUILD and .SRCINFO")
    gen_parser.add_argument("project", choices=sorted(PACKAGES.keys()))
    gen_parser.add_argument("source_dir", type=Path)
    gen_parser.add_argument("output_dir", type=Path)
    aur_group = gen_parser.add_mutually_exclusive_group()
    aur_group.add_argument("--aur-json", help="Published AUR state JSON or file path")
    aur_group.add_argument("--from-aur", action="store_true", help="Read published package state from AUR")

    args = parser.parse_args(argv)
    if args.command == "generate":
        aur_state = _load_aur_json(args.aur_json)
        result = generate(args.project, args.source_dir, args.output_dir, aur_state, from_aur=args.from_aur)
        print(json.dumps(result, indent=2))
        return 0
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
