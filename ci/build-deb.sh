#!/bin/bash
set -euo pipefail

suite=${1:?Debian suite required}
arch=${2:?Debian architecture required}
export SOURCE_DATE_EPOCH=${3:?source commit timestamp required}
archive=${4:?source archive required}
output=${5:?artifact directory required}
export DEBIAN_FRONTEND=noninteractive
export DEB_BUILD_OPTIONS="${DEB_BUILD_OPTIONS:+$DEB_BUILD_OPTIONS }noautodbgsym"

case "$suite" in
    bookworm) revision=deb12u1 ;;
    trixie) revision=deb13u1 ;;
    *) echo "Unsupported Debian suite: $suite" >&2; exit 1 ;;
esac
case "$arch" in
    amd64|arm64|armhf) ;;
    *) echo "Unsupported Debian architecture: $arch" >&2; exit 1 ;;
esac
. /etc/os-release
test "$ID" = debian
test "$VERSION_CODENAME" = "$suite"
test "$(dpkg --print-architecture)" = "$arch"
[[ "$SOURCE_DATE_EPOCH" =~ ^[0-9]+$ ]]

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/lightning-detect"
tar -xf "$archive" -C "$work/lightning-detect"
mkdir -p "$output"
output=$(realpath "$output")
cd "$work/lightning-detect"

apt-get update
apt-get install -y --no-install-recommends build-essential dpkg-dev
apt-get build-dep -y --no-install-recommends .

base_version=$(dpkg-parsechangelog -S Version)
maintainer=$(dpkg-parsechangelog -S Maintainer)
stamp=$(date -u -d "@$SOURCE_DATE_EPOCH" +%Y%m%d%H%M)
build_date=$(LC_ALL=C date -u -R -d "@$SOURCE_DATE_EPOCH")
version="$base_version+$revision+$stamp"
dpkg --validate-version "$version"
dpkg --compare-versions "$version" gt "$base_version"

{
    printf 'lightning-detect (%s) %s; urgency=medium\n\n' "$version" "$suite"
    printf '  * Build Debian packages from this source commit.\n\n'
    printf ' -- %s  %s\n\n' "$maintainer" "$build_date"
    cat debian/changelog
} > debian/changelog.release
mv debian/changelog.release debian/changelog

# Build one canonical Architecture: all source companion in each suite.
if [[ "$arch" = amd64 ]]; then
    (cd "$work" && dpkg-source -b lightning-detect)
    source_files=("$work/lightning-detect_$version.dsc" "$work/lightning-detect_$version.tar.xz")
    package="$work/source-package"
    install -d "$package/DEBIAN" "$package/usr/src/lightning-detect" "$package/usr/share/doc/lightning-detect-src"
    install -m 0644 "${source_files[@]}" "$package/usr/src/lightning-detect/"
    install -m 0644 debian/copyright "$package/usr/share/doc/lightning-detect-src/"
    gzip -n -9 < debian/changelog > "$package/usr/share/doc/lightning-detect-src/changelog.gz"
    installed_size=$(du --apparent-size -sk "$package/usr" | cut -f 1)
    cat > "$package/DEBIAN/control" <<EOF
Package: lightning-detect-src
Source: lightning-detect
Version: $version
Architecture: all
Section: devel
Priority: optional
Installed-Size: $installed_size
Maintainer: $maintainer
Homepage: https://github.com/bareboat-necessities/lightning-detect
Description: Debian source files for lightning-detect
 This package installs the source description and archive under
 /usr/src/lightning-detect/ for extraction with dpkg-source.
EOF
    (cd "$package" && find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums)
    dpkg-deb --root-owner-group --build "$package" "$output/lightning-detect-src_${version}_all.deb"
    install -m 0644 "${source_files[@]}" "$output/"
fi

dpkg-buildpackage --build=binary --no-sign
stem="$work/lightning-detect_${version}_$arch"
install -m 0644 "$stem.deb" "$stem.buildinfo" "$stem.changes" "$output/"
