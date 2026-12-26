#!/usr/bin/env bash
set -euo pipefail

# 空白を含む別の場所に展開し、テスト用クライアント以外からは開発環境を参照しない。
client=$(command -v python)
directory="$RUNNER_TEMP/Relocated app"
mkdir -p "$directory"
ditto -x -k "$RUNNER_TEMP/candidate.zip" "$directory"
app="$directory/ADAPT-IVE.app"
contents="$app/Contents"
bin="$contents/MacOS"
sample="$contents/Resources/SDK/Reader/examples/reader-plugin"
arch=$(uname -m)

# ZIP内のライセンスもWindowsのインストール試験と同じ基準で確認する。
cmake "-Ddirectory=$contents/Resources/licenses" "-Dqt_version=$QT_VERSION" -Dwith_mcp=ON \
    -P IVE/Tests/CheckLicenses.cmake

# 展開した配布SDKを使い、検証中の.appと同じCPU向けにデモを構築する。
demos="$RUNNER_TEMP/demos"
cmake -S examples -B "$RUNNER_TEMP/demo-build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
    -DIVE_PLUGIN_SDK="$contents/Resources/SDK/Reader/include" -DCMAKE_INSTALL_PREFIX="$demos"
cmake --build "$RUNNER_TEMP/demo-build" --parallel 3
cmake --install "$RUNNER_TEMP/demo-build"

# .appの外に配置するReaderは個別に署名する。署名の検証はZIPを展開した後に行う。
for library in "$demos/plugins/readers/"*.dylib
do
    lipo "$library" -verify_arch "$arch"
    codesign --force --sign - "$library"
done
ditto -c -k --norsrc "$demos" "$RUNNER_TEMP/demos.zip"

export PATH=/usr/bin:/bin:/usr/sbin:/sbin
unset DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH PYTHONHOME PYTHONPATH

codesign --verify --deep --strict --verbose=2 "$app"

# Finderが参照するアイコンを、署名済みの配布物から実際に展開して確認する。
icon=$(plutil -extract CFBundleIconFile raw "$contents/Info.plist")
iconutil -c iconset "$contents/Resources/$icon" -o "$RUNNER_TEMP/ive.iconset"
test -s "$RUNNER_TEMP/ive.iconset/icon_512x512@2x.png"

# GUIを開くだけでは使用されないプラグインも含め、ビルド環境の絶対パスを検出する。
while IFS= read -r -d '' file
do
    if [[ "$(file -b "$file")" != *Mach-O* ]]; then
        continue
    fi
    lipo "$file" -verify_arch "$arch"
    otool -arch "$arch" -L "$file" | sed '1d' | awk '
        $1 !~ /^(@rpath\/|@loader_path\/|@executable_path\/|\/usr\/lib\/|\/System\/Library\/)/ {
            print "Unexpected dependency:", $0
            failed=1
        }
        END {exit failed}
    '
done < <(find "$contents" -type f -print0)

# 同梱したヘッダとサンプルだけで外部Readerを作って読み込む。
# アプリとは別にアドホック署名したプラグインを読み込めることを確認する。
reader="$directory/libExampleIVEReader.dylib"
clang++ -std=c++20 -dynamiclib -I"$contents/Resources/SDK/Reader/include" "$sample/Reader.cpp" -o "$reader"
codesign --force --sign - "$reader"

# 起動中に停止した場合も、ジョブ全体のタイムアウト前にどこで待っているかを記録する。
echo "Starting ADAPT-IVE on $arch, macOS $(sw_vers -productVersion)"
IVE_USER_DATA_DIR="$directory/Smoke" QT_LOGGING_RULES="qt.qpa.gl=true" "$bin/ADAPT-IVE" --smoke-test &
pid=$!
for ((i = 0; i < 120; ++i))
do
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
done
if kill -0 "$pid" 2>/dev/null; then
    echo "::error::ADAPT-IVE did not finish the startup smoke test within 120 seconds."
    # 実行中のアプリだけを調べる。バイナリ一覧や環境情報は公開ログに出さない。
    trace="$RUNNER_TEMP/ive-startup.txt"
    if sample "$pid" 2 10 -file "$trace"; then
        awk '/^Call graph:/ {show=1} /^Total number in stack|^Binary Images:/ {exit} show && ++n <= 150' "$trace"
    fi
    kill "$pid" 2>/dev/null || true
    exit 1
fi
wait "$pid"

echo "Checking the SDK reader"
"$bin/ADAPT-IVE-ReaderCheck" "$reader" "$sample/points.xyz" --bpos 1
"$client" IVE/Tests/InstalledDemosTest.py "$bin" "$RUNNER_TEMP/demos.zip"
"$client" IVE/Tests/InstalledMCPTest.py "$bin/ADAPT-IVE-MCP" "$reader"

# テストで.app内に設定やデータが書き込まれていないことを再確認し、検証したZIPをそのまま公開候補にする。
codesign --verify --deep --strict "$app"
version=$(plutil -extract CFBundleLongVersionString raw "$contents/Info.plist")
package="ADAPT-IVE-$version-macOS-$arch"
mv "$RUNNER_TEMP/candidate.zip" "$RUNNER_TEMP/$package.zip"
echo "package=$package" >> "$GITHUB_OUTPUT"
demo_package="ADAPT-IVE-Demos-$version-macOS-$arch"
mv "$RUNNER_TEMP/demos.zip" "$RUNNER_TEMP/$demo_package.zip"
echo "demos=$demo_package" >> "$GITHUB_OUTPUT"
echo "$package.zip verified on $(sw_vers -productVersion)" >> "$GITHUB_STEP_SUMMARY"

# 展開前にダウンロードしたZIPを照合できるよう、検証済みのファイルのハッシュを記録する。
(cd "$RUNNER_TEMP" && shasum -a 256 "$package.zip" "$demo_package.zip") >> "$GITHUB_STEP_SUMMARY"

# 成果物のダウンロード時にも、同梱したQtと同じ版のソース取得先を案内する。
{
    echo
    echo "Qt $QT_VERSION (LGPLv3) corresponding source"
    grep '^https://download.qt.io/.*/submodules/' "$contents/Resources/licenses/Qt.txt" | sed 's/^/- /'
} >> "$GITHUB_STEP_SUMMARY"
