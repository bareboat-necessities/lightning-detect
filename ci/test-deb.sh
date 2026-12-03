#!/bin/bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive

fail() { printf 'lightning-detect smoke test: %s\n' "$*" >&2; exit 1; }

suite=${1:?Debian suite required}
arch=${2:?Debian architecture required}
directory=$(realpath "${3:?artifact directory required}")
. /etc/os-release
test "$ID" = debian
test "$VERSION_CODENAME" = "$suite"
test "$(dpkg --print-architecture)" = "$arch"

shopt -s nullglob
packages=("$directory"/lightning-detect_*_"$arch".deb)
test "${#packages[@]}" -eq 1
runtime=${packages[0]}
test "$(dpkg-deb -f "$runtime" Package)" = lightning-detect
test "$(dpkg-deb -f "$runtime" Architecture)" = "$arch"
version=$(dpkg-deb -f "$runtime" Version)

apt-get update
apt-get install -y --no-install-recommends "$runtime"
installed_version=$(dpkg-query -W -f='${Version}' lightning-detect)
test "$installed_version" = "$version" || fail "installed version is $installed_version, expected $version"
program_version=$(lightning-detect --version)
test "$program_version" = "lightning-detect ${version%%+*}" || fail "unexpected program version '$program_version'"
help=$(lightning-detect --help)
[[ "$help" == *lightning-detect* ]] || fail 'help did not identify the program'
test -x /usr/bin/notify-send || fail 'desktop notification dependency is missing'

if [[ "$arch" = amd64 ]]; then
    source_package="$directory/lightning-detect-src_${version}_all.deb"
    apt-get install -y --no-install-recommends dpkg-dev "$source_package"
    test "$(dpkg-query -W -f='${Architecture} ${Version}' lightning-detect-src)" = "all $version"
    source_dir=/usr/src/lightning-detect
    cmp "$source_dir/lightning-detect_$version.dsc" "$directory/lightning-detect_$version.dsc"
    cmp "$source_dir/lightning-detect_$version.tar.xz" "$directory/lightning-detect_$version.tar.xz"
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    dpkg-source --require-strong-checksums -x "$source_dir/lightning-detect_$version.dsc" "$work/lightning-detect"
    test -s "$work/lightning-detect/CMakeLists.txt"
    test "$(dpkg-parsechangelog -l "$work/lightning-detect/debian/changelog" -S Version)" = "$version"
fi
