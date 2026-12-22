#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# The D3D12 Agility SDK for the windows-rhi-d3d12 cell, through Maul RHI's
# own tools/ci_agility.sh at the version cmake/Rhi.cmake pins: it fetches
# the SDK's NuGet package, checks its digest and unpacks it into
# out/agility, where the preset's MAUL_VFX_D3D12_AGILITY points. maul-vfx
# keeps no copy of the version or the digest; both move with the pin.
#
# usage: tools/ci_agility.sh (from the repository's root)
set -euo pipefail

version=$(sed -n 's/^set(MAUL_VFX_RHI_VERSION \([0-9.]*\))$/\1/p' cmake/Rhi.cmake)
[ -n "$version" ] || { echo "no MAUL_VFX_RHI_VERSION in cmake/Rhi.cmake" >&2; exit 1; }
rm -rf out/maul-rhi-tools
git -c advice.detachedHead=false clone -q --depth 1 --branch "v$version" \
    https://github.com/Rawframe-Project/maul-rhi.git out/maul-rhi-tools
# GitHub's windows-2025 image has had no unzip since 2026-12-10, and Maul
# RHI's script up to 0.39.0 calls `unzip -q ARCHIVE -d DIRECTORY`. Windows'
# own tar reads zip archives, so it stands in, by full path because Git's
# tar reads none. It goes when the pinned release needs no unzip.
if ! command -v unzip > /dev/null; then
    unzip() {
        [ "$#" -eq 4 ] && [ "$1" = -q ] && [ "$3" = -d ] ||
            { echo "unzip stand-in: unknown arguments: $*" >&2; return 2; }
        mkdir -p "$4"
        "$(cygpath -u "$SYSTEMROOT")/System32/tar.exe" -xf "$2" -C "$4"
    }
    export -f unzip
fi
bash out/maul-rhi-tools/tools/ci_agility.sh
