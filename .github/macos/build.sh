#!/usr/bin/env bash
set -euo pipefail

deps="$RUNNER_TEMP/deps"
qt="$deps/qt/$QT_VERSION/macos"
parser="$RUNNER_TEMP/parser"
build="$RUNNER_TEMP/ive"
export CC=clang CXX=clang++

# ランナーのメモリに合わせ、テンプレートの明示インスタンス化を同時に複数走らせない。
cmake -S OpenADAPT -B "$parser" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$RUNNER_TEMP/openadapt-install" -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" \
    -DENABLE_PREBUILT_PARSER=ON -DPREBUILT_PARSER_CONFIG="$PWD/IVE/PrebuiltParserConfig.cmake" \
    -DBUILD_SHARED_LIBS=OFF -DBUILD_TEST=OFF -DBUILD_EXAMPLES=OFF
cmake --build "$parser" --parallel 1
cmake --install "$parser"

# Qt・VTKは同じQt 6で構築したものに固定する。Apple Clangではモジュール走査を使用しない。
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$RUNNER_TEMP/install" -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" \
    -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DOpenADAPT_DIR="$RUNNER_TEMP/openadapt-install/cmake" \
    -DCMAKE_PREFIX_PATH="$qt;$deps/vtk;$deps/ryml;$deps/rapidjson" \
    -DBUILD_TESTING=ON
cmake --build "$build" --parallel 2 --target IVE IVECoreTest IVECalculationTest IVESelectionTest IVEReaderTest
ctest --test-dir "$build" --output-on-failure --no-tests=error -R '^IVE(Core|Calculation|Selection|Readers)$'
cmake --install "$build"
