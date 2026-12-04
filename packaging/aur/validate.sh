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
[[ $new_pkgver == *.g"${revision:0:12}" ]]
if [[ $new_pkgver != "$old_pkgver" ]]; then
  sed -i 's/^pkgrel=.*/pkgrel=1/' PKGBUILD
else
  sed -i "s/^pkgrel=.*/pkgrel=$old_pkgrel/" PKGBUILD
fi
runuser -u builder -- makepkg --printsrcinfo > .SRCINFO
grep -Eq "^[[:space:]]*source = .*::git[+]https://github[.]com/Nythera-Dev/${repo}[.]git#branch=testing$" .SRCINFO
runuser -u builder -- makepkg --printsrcinfo | diff -u .SRCINFO -

if [[ $project != lib ]]; then
  # -U resolves official runtime dependencies from the same Arch snapshot.
  pacman -U --needed --noconfirm /inputs/*.pkg.tar.zst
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
packages=(./*.pkg.tar.zst)
if (( ${#packages[@]} != 1 )); then
  echo "Expected one runtime package for $project, got ${#packages[@]}" >&2
  exit 1
fi
package=${packages[0]}
pacman -U --needed --noconfirm "$package"
runuser -u builder -- makepkg --printsrcinfo | diff -u .SRCINFO -

check_linkage() {
  ldd -r "$1" 2>&1 | tee /tmp/nythera-linkage
  if grep -E 'not found|undefined symbol' /tmp/nythera-linkage; then
    exit 1
  fi
}

pkgconf --exists nythera-lib
if [[ $project == lib ]]; then
  check_linkage /usr/lib/libnythera_lib.so
  grep -q 'libblake3\.so' /tmp/nythera-linkage
  grep -q 'libxxhash\.so' /tmp/nythera-linkage
  test -r /usr/share/nythera-lib/assets/fonts/NytheraDisplay-Regular.ttf
  test -r /usr/share/nythera-lib/assets/fonts/tabler.json
  test -r /usr/share/nythera-lib/assets/translations/en.json
else
  # Confirm makepkg resolved the SONAME and pacman can satisfy it.
  soname_dependency=$(bsdtar -xOf "$package" .PKGINFO |
    sed -n 's/^depend = \(libnythera_lib\.so=[^ ]*\)$/\1/p')
  test -n "$soname_dependency"
  pacman -T "$soname_dependency"
fi

if [[ $project == files ]]; then
  check_linkage /usr/bin/nythera-file-manager
  grep -q 'libarchive\.so' /tmp/nythera-linkage
  grep -q 'libgdk_pixbuf-2\.0\.so' /tmp/nythera-linkage
  pkgconf --exists nythera-checksum libblake3 libxxhash
  check_linkage /usr/lib/nythera-admin-helper
  if grep -q 'libnythera_lib' /tmp/nythera-linkage; then
    exit 1
  fi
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
  test -r /usr/share/applications/dev.nythera.Nythera.desktop
  test -r /usr/share/icons/hicolor/scalable/apps/nythera.svg
  test -r /usr/share/bash-completion/completions/nythera.bash
fi

owner=$(stat -c '%u' /outputs)
group=$(stat -c '%g' /outputs)
install -d -o "$owner" -g "$group" /outputs/metadata "/outputs/metadata/$project"
install -m 0644 -o "$owner" -g "$group" PKGBUILD .SRCINFO "/outputs/metadata/$project/"
install -m 0644 -o "$owner" -g "$group" "$package" /outputs/
