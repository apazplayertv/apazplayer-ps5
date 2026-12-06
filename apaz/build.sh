#!/usr/bin/env bash
# ApazPlayer PS5 - Reproducible local build, no publication or console deployment.
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
if [[ $root == *' '* ]]; then
    # Host Ninja recipes use unquoted include flags: give this checkout a stable alias.
    alias_root="$HOME/apazplayer-ps5"
    if [[ -e $alias_root || -L $alias_root ]]; then
        [[ $(realpath "$alias_root") == $(realpath "$root") ]] || {
            echo "The path $alias_root already refers to another checkout" >&2; exit 2;
        }
    else
        ln -s -- "$root" "$alias_root"
    fi
    exec bash "$alias_root/apaz/build.sh" "$@"
fi
cd "$root"
export HOST_CXX=${HOST_CXX:-clang++-18} HOST_CC=${HOST_CC:-clang-18}
export BUILD_JOBS=${BUILD_JOBS:-4}
export LLVM_CONFIG=${LLVM_CONFIG:-/usr/bin/llvm-config-18}
case ${1:-preview} in
    preview) exec bash opengl-ui/tools/host-snapshots.sh "${@:2}" ;;
    test) exec bash opengl-ui/tools/run-tests.sh "${@:2}" ;;
    native)
        export PS5_BUILTINS
        PS5_BUILTINS=$(python3 apaz/prepare-builtins.py)
        build=${APAZ_BUILD_DIR:-"$HOME/apazplayer-ps5-build"}
        unset TV_TEST_TITLE TV_TEST_VERSION
        bash opengl-ui/ps5/assemble.sh "$build"
        make -C "$build" app
        python3 apaz/verify-package.py "$build/dist/PPSA88127"
        ;;
    *) echo 'Usage: bash apaz/build.sh preview|test|native' >&2; exit 2 ;;
esac
