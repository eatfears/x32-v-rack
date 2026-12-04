#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cmake_bin=cmake
if ! command -v "$cmake_bin" >/dev/null 2>&1; then
    cmake_bin=/Applications/CMake.app/Contents/bin/cmake
fi
if [ ! -x "$cmake_bin" ] && ! command -v "$cmake_bin" >/dev/null 2>&1; then
    echo 'CMake 3.20+ required.' >&2
    exit 1
fi
"$cmake_bin" -S "$project_dir" -B "$project_dir/build/macos" -DCMAKE_BUILD_TYPE=Release "$@"
"$cmake_bin" --build "$project_dir/build/macos" --config Release --parallel
"$cmake_bin" --build "$project_dir/build/macos" --config Release --target macos-package --parallel
