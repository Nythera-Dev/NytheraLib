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
cp "$source/packaging/aur/PKGBUILD" "$work/inputs/"
cp "$pipeline/packaging/aur/validate.sh" "$work/validate.sh"
if [[ -n $library ]]; then
  cp "$library"/*.pkg.tar.zst "$work/inputs/"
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
