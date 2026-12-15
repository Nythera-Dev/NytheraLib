#!/usr/bin/env bash
# Stage a Git bundle and run package validation in a disposable Arch container.
set -euo pipefail

project=$1
source=$2
pipeline=$3
output=$4
archive=$5
image=$6
library=${7:-}
shell_checks=${8:-false}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$output" "$work/inputs"
git -C "$source" bundle create "$work/inputs/source.bundle" HEAD
git -C "$source" rev-parse HEAD > "$work/inputs/revision"

cp "$pipeline/packaging/aur/validate.sh" "$work/validate.sh"
# Keep package identities and SONAMEs in sync with the release planner.
PYTHONDONTWRITEBYTECODE=1 python3 - "$pipeline/packaging/aur" "$source" "$work/inputs" > "$work/inputs/modules" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
from pathlib import Path
from metadata import render_pkgbuild
from plan import MODULES, module_package, module_soname
source, inputs = map(Path, sys.argv[2:])
template = (source / "packaging/aur/PKGBUILD").read_text()
version = (source / "VERSION").read_text().strip()
revision = (inputs / "revision").read_text().strip()
(inputs / "PKGBUILD").write_text(render_pkgbuild(template, version, 1, revision))
for module in MODULES:
    print(module, module_package(module), module_soname(module), sep="\t")
PY
if [[ -n $library ]]; then
  shopt -s nullglob
  packages=("$library"/*.pkg.tar.zst)
  if (( ${#packages[@]} == 0 )); then
    echo "No library packages found in $library" >&2
    exit 1
  fi
  cp "${packages[@]}" "$work/inputs/"
fi

options=()
if [[ $shell_checks == true || $shell_checks == release ]]; then
  mkdir -p "$PWD/.ccache"
  options+=(--mount "type=bind,src=$PWD/.ccache,dst=/ccache")
fi

docker run --rm "${options[@]}" \
  --env "ARCHIVE=$archive" \
  --env "SHELL_CHECKS=$shell_checks" \
  --mount "type=bind,src=$work/inputs,dst=/inputs,readonly" \
  --mount "type=bind,src=$output,dst=/outputs" \
  --mount "type=bind,src=$work/validate.sh,dst=/validate.sh,readonly" \
  "$image" bash /validate.sh "$project"
