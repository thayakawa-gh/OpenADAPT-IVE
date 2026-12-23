#!/usr/bin/env bash
set -euo pipefail

parser="$RUNNER_TEMP/parser"
export CC=clang CXX=clang++

# ランナーのメモリに合わせ、テンプレートの明示インスタンス化を同時に複数走らせない。
cmake -S OpenADAPT -B "$parser" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$RUNNER_TEMP/openadapt-install" -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" \
    -DENABLE_PREBUILT_PARSER=ON -DPREBUILT_PARSER_CONFIG="$PWD/IVE/PrebuiltParserConfig.cmake" \
    -DBUILD_SHARED_LIBS=OFF -DBUILD_TEST=OFF -DBUILD_EXAMPLES=OFF
cmake --build "$parser" --parallel 1
cmake --install "$parser"
