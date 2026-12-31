#!/usr/bin/env bash
# fetch-7zz.sh DEST_DIR: the official 7-Zip console (static 7zzs, installed as DEST_DIR/7zz) plus its License.txt,
# pinned and sha256-checked. HX-Erabu runs it as a child process for encrypted 7z, RAR4/RAR5 (unRAR: decode only,
# allowed by its license) and volume sets. Used by ci.yml and build-appimage.sh.
#   SEVENZIP_CACHE  where the tarball is kept between runs (default: DEST_DIR)
set -euo pipefail

VERSION=25.01
TAG=2501
SHA256_x86_64=4ca3b7c6f2f67866b92622818b58233dc70367be2f36b498eb0bdeaaa44b53f4
SHA256_aarch64=39c5140f02ce4436599303c59a149f654cb1bbc47cdc105a942120d747ae040d

dest="${1:?usage: fetch-7zz.sh DEST_DIR}"
arch="${ERABU_APPIMAGE_ARCH:-$(uname -m)}"
case "${arch}" in
    x86_64) asset="7z${TAG}-linux-x64.tar.xz"; sum="${SHA256_x86_64}" ;;
    aarch64 | arm64) asset="7z${TAG}-linux-arm64.tar.xz"; sum="${SHA256_aarch64}" ;;
    *) echo "fetch-7zz: unsupported arch ${arch}" >&2; exit 2 ;;
esac
cache="${SEVENZIP_CACHE:-${dest}}"
mkdir -p "${dest}" "${cache}"
tarball="${cache}/${asset}"
if [[ ! -f "${tarball}" ]] || ! echo "${sum}  ${tarball}" | sha256sum -c --status; then
    curl --fail --silent --show-error --location --retry 3 --output "${tarball}.tmp" \
        "https://github.com/ip7z/7zip/releases/download/${VERSION}/${asset}"
    mv "${tarball}.tmp" "${tarball}"
fi
echo "${sum}  ${tarball}" | sha256sum -c --quiet
work="$(mktemp -d)"
trap 'rm -rf "${work}"' EXIT
tar -C "${work}" -xJf "${tarball}" 7zzs License.txt
install -m 0755 "${work}/7zzs" "${dest}/7zz"
install -m 0644 "${work}/License.txt" "${dest}/7zz-License.txt"
"${dest}/7zz" i | grep -q Rar5 || { echo "fetch-7zz: 7zz has no RAR5 codec" >&2; exit 1; }
echo "7zz ${VERSION} -> ${dest}/7zz"
