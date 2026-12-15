#!/usr/bin/env bash
# Run as root inside a disposable archlinux:base-devel container.
set -euo pipefail

project=$1
revision=$(cat /inputs/revision)
[[ $revision =~ ^[0-9a-f]{40}$ ]]
[[ $ARCHIVE =~ ^[0-9]{4}/[0-9]{2}/[0-9]{2}$ ]]
# The pacman variables are expanded by pacman when it reads the mirrorlist.
# shellcheck disable=SC2016
printf 'Server = https://archive.archlinux.org/repos/%s/$repo/os/$arch\n' "$ARCHIVE" > /etc/pacman.d/mirrorlist
pacman -Syyuu --needed --noconfirm archlinux-keyring git sudo
useradd --create-home builder
printf 'builder ALL=(root) NOPASSWD: /usr/bin/pacman\n' > /etc/sudoers.d/aur-build
chmod 0440 /etc/sudoers.d/aur-build

case "$project" in
  lib) repo=NytheraLib ;;
  files) repo=Nythera-Files ;;
  shell) repo=Nythera-Shell ;;
  *) exit 2 ;;
esac

git init --bare /work/source.git
git -C /work/source.git symbolic-ref HEAD refs/heads/testing
git -C /work/source.git fetch /inputs/source.bundle HEAD:refs/heads/testing
test "$(git -C /work/source.git rev-parse HEAD)" = "$revision"
git config --file /etc/makepkg.d/gitconfig "url.file:///work/source.git.insteadOf" "https://github.com/Nythera-Dev/$repo.git"

install -d -o builder "/work/$project"
cd "/work/$project"
install -o builder /inputs/PKGBUILD PKGBUILD
old_pkgver=$(sed -n 's/^pkgver=//p' PKGBUILD)
old_pkgrel=$(sed -n 's/^pkgrel=//p' PKGBUILD)
test -n "$old_pkgver" && test -n "$old_pkgrel"

# The Git URL resolves to the local testing branch containing only this snapshot.
# Keep the tracked branch in the recipe that AUR helpers will receive.
runuser -u builder -- makepkg --nobuild --nodeps --noconfirm
new_pkgver=$(sed -n 's/^pkgver=//p' PKGBUILD)
test "$new_pkgver" = "$(git -C /work/source.git show HEAD:VERSION)"
test "$(sed -n 's/^pkgrel=//p' PKGBUILD)" = "$old_pkgrel"
runuser -u builder -- makepkg --printsrcinfo > .SRCINFO
grep -Eq "^[[:space:]]*source = .*::git[+]https://github[.]com/Nythera-Dev/${repo}[.]git#branch=testing$" .SRCINFO
runuser -u builder -- makepkg --printsrcinfo | diff -u .SRCINFO -

if [[ $project != lib ]]; then
  # -U resolves official runtime dependencies from the same Arch snapshot.
  shopt -s nullglob
  library_packages=(/inputs/*.pkg.tar.zst)
  module_count=$(wc -l < /inputs/modules)
  if (( ${#library_packages[@]} != module_count )); then
    echo "Expected $module_count library packages, got ${#library_packages[@]}" >&2
    exit 1
  fi
  selected=()
  while IFS=$'\t' read -r module name soname; do
    if [[ $project == shell && ( $module == discovery || $module == metadata-* ) ]]; then
      continue
    fi
    matches=(/inputs/"$name"-*.pkg.tar.zst)
    test "${#matches[@]}" = 1
    selected+=("${matches[0]}")
  done < /inputs/modules
  pacman -U --needed --noconfirm "${selected[@]}"
fi
if [[ $project == shell && ( $SHELL_CHECKS == true || $SHELL_CHECKS == release ) ]]; then
  # Development CI runs the debug checks. A release also needs an installable package.
  runuser -u builder -- makepkg --syncdeps --nobuild --noconfirm
  pacman -S --needed --noconfirm ccache clang dbus just noto-fonts
  output_owner=$(stat -c '%u:%g' /outputs)
  chown -R builder:builder /ccache
  trap 'chown -R "$output_owner" /ccache' EXIT
  (
    export CCACHE_DIR=/ccache CCACHE_MAXSIZE=1G
    cd src/nythera
    runuser -u builder -- just build
    runuser -u builder -- dbus-run-session -- just test debug --print-errorlogs
    runuser -u builder -- just lint
  )
  if [[ $SHELL_CHECKS == true ]]; then
    exit 0
  fi
fi

runuser -u builder -- makepkg --syncdeps --noconfirm
shopt -s nullglob
packages=(./*.pkg.tar.zst)
expected_count=1
if [[ $project == lib ]]; then
  expected_count=$(wc -l < /inputs/modules)
fi
if (( ${#packages[@]} != expected_count )); then
  echo "Expected $expected_count runtime packages for $project, got ${#packages[@]}" >&2
  exit 1
fi
declare -A package_files=()
for package in "${packages[@]}"; do
  name=$(bsdtar -xOf "$package" .PKGINFO | sed -n 's/^pkgname = //p')
  test -n "$name"
  if [[ -n ${package_files[$name]:-} ]]; then
    echo "Duplicate package $name" >&2
    exit 1
  fi
  package_files[$name]=$package
done
if [[ $project == lib ]]; then
  while IFS=$'\t' read -r module name soname; do
    test -n "${package_files[$name]:-}"
  done < /inputs/modules
else
  case "$project" in
    files) name=nythera-files-git ;;
    shell) name=nythera-git ;;
  esac
  test -n "${package_files[$name]:-}"
fi
pacman -U --needed --noconfirm "${packages[@]}"
runuser -u builder -- makepkg --printsrcinfo | diff -u .SRCINFO -

check_linkage() {
  ldd -r "$1" 2>&1 | tee /tmp/nythera-linkage
  if grep -E 'not found|undefined symbol' /tmp/nythera-linkage; then
    exit 1
  fi
}

check_owner() {
  test "$(pacman -Qqo "$1")" = "$2"
}

check_modules() {
  local module name soname soname_version soname_major
  while IFS=$'\t' read -r module name soname; do
    # Shell deliberately does not use Discovery or the metadata modules.
    if [[ $project == shell && ( $module == discovery || $module == metadata-* ) ]]; then
      continue
    fi
    pkgconf --exists "nythera-$module"
    check_owner "/usr/lib/$soname" "$name"
    check_owner "/usr/lib/pkgconfig/nythera-$module.pc" "$name"
    soname_version=$(readelf -d "/usr/lib/$soname" |
      sed -n 's/.*(SONAME).*\[\(.*\)\].*/\1/p')
    if [[ ! $soname_version =~ ^${soname//./\\.}\.([0-9]+)$ ]]; then
      echo "Unexpected SONAME for $module: $soname_version" >&2
      exit 1
    fi
    soname_major=${BASH_REMATCH[1]}
    check_owner "/usr/lib/$soname_version" "$name"
    readelf -d "/usr/lib/$soname_version" | grep -Fq "[$soname_version]"
    check_linkage "/usr/lib/$soname"
    if [[ $project == lib ]]; then
      bsdtar -xOf "${package_files[$name]}" .PKGINFO |
        grep -Fxq "provides = $soname=$soname_major-64"
      case "$module" in
        metadata-documents|metadata-media|metadata-images) ;;
        *)
          pacman -Qlq "$name" | grep -E '^/usr/include/nythera-lib/.*\.h(pp)?$' >/dev/null
          ;;
      esac
    else
      local dependency
      dependency=$(bsdtar -xOf "${packages[0]}" .PKGINFO |
        sed -n "s/^depend = \\(${soname//./\\.}=$soname_major\\(-64\\)\\?\\)$/\\1/p")
      test -n "$dependency"
      pacman -T "$dependency"
      bsdtar -xOf "${packages[0]}" .PKGINFO |
        grep -Eq "^depend = $name([<>=].*)?$"
    fi
  done < /inputs/modules
}

check_modules
if [[ $project == lib ]]; then
  check_owner /usr/share/nythera-lib/assets/fonts/NytheraDisplay-Regular.ttf nythera-lib-core-git
  check_owner /usr/lib/pkgconfig/nythera-checksum.pc nythera-lib-filesystem-git
  pkgconf --exists nythera-checksum
  test -r /usr/share/nythera-lib/assets/fonts/NytheraDisplay-Regular.ttf
  test -r /usr/share/nythera-lib/assets/fonts/tabler.json
  test -r /usr/share/nythera-lib/assets/translations/en.json
fi

if [[ $project == files ]]; then
  check_linkage /usr/bin/nythera-file-manager
  if grep -q 'libnythera_lib' /tmp/nythera-linkage; then
    exit 1
  fi
  grep -q 'libarchive\.so' /tmp/nythera-linkage
  grep -q 'libgdk_pixbuf-2\.0\.so' /tmp/nythera-linkage
  pkgconf --exists nythera-checksum libblake3 libxxhash cairo
  bsdtar -xOf "${packages[0]}" .PKGINFO | grep -Fxq 'depend = cairo'
  for helper in admin properties; do
    check_linkage "/usr/lib/nythera-$helper-helper"
    if grep -q 'libnythera_' /tmp/nythera-linkage; then
      exit 1
    fi
  done
  test -r /usr/share/nythera/files-assets/LICENSE
  test -r /usr/share/pixmaps/dev.nythera.FileManager.png
  desktop-file-validate /usr/share/applications/dev.nythera.FileManager.desktop
  for entry in admin-session:nythera-admin-helper modify-properties:nythera-properties-helper; do
    helper="/usr/lib/${entry#*:}"
    policy="/usr/share/polkit-1/actions/dev.nythera.Files.${entry%:*}.policy"
    test "$(stat -c '%u:%a' "$helper")" = 0:755
    test "$(stat -c '%u:%a' "$policy")" = 0:644
    grep -Fq ">$helper</annotate>" "$policy"
  done
elif [[ $project == shell ]]; then
  check_linkage /usr/bin/nythera
  if grep -Eq 'libnythera_(lib|discovery|metadata_)' /tmp/nythera-linkage; then
    exit 1
  fi
  test -r /usr/share/applications/dev.nythera.Nythera.desktop
  test -r /usr/share/icons/hicolor/scalable/apps/nythera.svg
  test -r /usr/share/bash-completion/completions/nythera.bash
fi

owner=$(stat -c '%u' /outputs)
group=$(stat -c '%g' /outputs)
install -d -o "$owner" -g "$group" /outputs/metadata "/outputs/metadata/$project"
install -m 0644 -o "$owner" -g "$group" PKGBUILD .SRCINFO "/outputs/metadata/$project/"
install -m 0644 -o "$owner" -g "$group" "${packages[@]}" /outputs/
