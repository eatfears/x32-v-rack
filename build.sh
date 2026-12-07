#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$project_dir"
cmake_bin=cmake
if ! command -v "$cmake_bin" >/dev/null 2>&1; then
    cmake_bin=/Applications/CMake.app/Contents/bin/cmake
fi
if [ ! -x "$cmake_bin" ] && ! command -v "$cmake_bin" >/dev/null 2>&1; then
    echo 'CMake 3.21+ required.' >&2
    exit 1
fi
"$cmake_bin" --preset release-macos "$@"
"$cmake_bin" --build --preset release-macos --parallel
"$cmake_bin" --build --preset release-macos --target macos-package --parallel
