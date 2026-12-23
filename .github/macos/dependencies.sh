#!/usr/bin/env bash
set -euo pipefail

# QtのmacOS版には両アーキテクチャが入っている。VTK等は実行中のMac向けにだけ構築する。
deps="$RUNNER_TEMP/deps"
work="$RUNNER_TEMP/sources"
mkdir -p "$work" "$deps/licenses"
cd "$work"
aqt install-qt mac desktop "$QT_VERSION" clang_64 --outputdir "$deps/qt"
qt="$deps/qt/$QT_VERSION/macos"
test -x "$qt/bin/macdeployqt"
# aqtの配布アーカイブに依存せず、使用したQtの版に対応するライセンスを収録する。
mkdir -p "$deps/licenses/Qt"
for license in GPL-3.0-only LGPL-3.0-only
do
    curl -fsSL --retry 3 "https://raw.githubusercontent.com/qt/qtbase/v$QT_VERSION/LICENSES/$license.txt" \
        -o "$deps/licenses/Qt/$license.txt"
done

# ライブラリごとにインストール先を分け、ビルド生成物はキャッシュに含めない。
install_library()
{
    local name=$1
    shift
    cmake -S "$name" -B "$name-build" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$deps/$name" \
        -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" -DCMAKE_PREFIX_PATH="$qt" \
        -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF "$@"
    cmake --build "$name-build" --parallel 2
    cmake --install "$name-build"
}

# RapidJSONはヘッダとCMakeパッケージだけを使用する。
mkdir rapidjson
curl -fsSL --retry 3 https://codeload.github.com/Tencent/rapidjson/tar.gz/297637bc0a0f00dc504dbc1a47ebdaa577f8ae19 |
    tar -xz -C rapidjson --strip-components=1
install_library rapidjson -DRAPIDJSON_BUILD_TESTS=OFF -DRAPIDJSON_BUILD_DOC=OFF \
    -DRAPIDJSON_BUILD_EXAMPLES=OFF -DCMAKE_INSTALL_DIR="$deps/rapidjson/lib/cmake/RapidJSON"
cp rapidjson/license.txt "$deps/licenses/RapidJSON.txt"

git clone --depth 1 --branch v0.10.0 --recurse-submodules --shallow-submodules https://github.com/biojppm/rapidyaml.git ryml
test "$(git -C ryml rev-parse HEAD)" = 653eac9741c7728f2a87435b981737894149e002
install_library ryml -DRYML_BUILD_TESTS=OFF -DRYML_BUILD_BENCHMARKS=OFF
cp ryml/LICENSE.txt "$deps/licenses/rapidyaml.txt"
cp ryml/ext/c4core/LICENSE.txt "$deps/licenses/c4core.txt"

# Qtはmacdeployqtで同梱する。VTKは必要なモジュールとその依存先を静的リンクし、
# 利用者のMacにHomebrewや別途インストールしたVTKを要求しない。
mkdir vtk
curl -fsSL --retry 3 https://codeload.github.com/Kitware/VTK/tar.gz/f49a1dbafa60b58ef22f6292ec58370453162192 |
    tar -xz -C vtk --strip-components=1
modules=()
for module in CommonCore CommonDataModel CommonExecutionModel CommonTransforms \
    FiltersCore FiltersGeneral FiltersHybrid FiltersSources InteractionStyle \
    RenderingCore RenderingOpenGL2 RenderingAnnotation RenderingLabel \
    RenderingVolume RenderingVolumeOpenGL2 IOExport GUISupportQt
do
    modules+=("-DVTK_MODULE_ENABLE_VTK_${module}=YES")
done
install_library vtk -DVTK_QT_VERSION=6 -DVTK_USE_COCOA=ON -DVTK_USE_X=OFF \
    -DVTK_BUILD_TESTING=OFF -DVTK_BUILD_EXAMPLES=OFF -DVTK_WRAP_PYTHON=OFF \
    -DVTK_GROUP_ENABLE_StandAlone=DONT_WANT -DVTK_GROUP_ENABLE_Rendering=DONT_WANT \
    -DVTK_GROUP_ENABLE_Qt=DONT_WANT -DVTK_SMP_IMPLEMENTATION_TYPE=STDThread "${modules[@]}"
cp -R "$deps/vtk/share/licenses/VTK" "$deps/licenses/VTK"
