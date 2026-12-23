#!/usr/bin/env bash
set -euo pipefail

app="$RUNNER_TEMP/install/ADAPT-IVE.app"
contents="$app/Contents"
bin="$contents/MacOS"
qt="$RUNNER_TEMP/deps/qt/$QT_VERSION/macos"

# Finderからもビルド時に指定した最小OSバージョンを確認できるようにする。
plutil -insert LSMinimumSystemVersion -string "$MACOSX_DEPLOYMENT_TARGET" "$contents/Info.plist"
licenses="$contents/Resources/licenses"
cp OpenADAPT/LICENSE "$licenses/OpenADAPT.txt"

# SDKの検査ツールにも本体と同じQtを使わせる。署名はすべての配置とパス修正の後で行う。
"$qt/bin/macdeployqt" "$app" -executable="$bin/ADAPT-IVE-ReaderCheck" \
    -libpath="$qt/lib" -no-strip -verbose=1

# 開発環境の検索パスを残さない。直接起動した検査ツールでも.app内のQtを解決できるようにする。
for executable in "$bin/ADAPT-IVE" "$bin/ADAPT-IVE-ReaderCheck"
do
    while IFS= read -r path
    do
        case "$path" in
            /*) install_name_tool -delete_rpath "$path" "$executable" ;;
        esac
    done < <(otool -l "$executable" | awk '/cmd LC_RPATH/ {getline; getline; print $2}')
    if ! otool -l "$executable" | grep -F 'path @executable_path/../Frameworks ' >/dev/null; then
        install_name_tool -add_rpath @executable_path/../Frameworks "$executable"
    fi
done

# onefileに格納するPythonと拡張モジュールにはPyInstallerがアドホック署名を付ける。
"$RUNNER_TEMP/mcp/bin/python" -m PyInstaller --noconfirm --onefile --name ADAPT-IVE-MCP \
    --distpath "$bin" --workpath "$RUNNER_TEMP/mcp-build" --specpath "$RUNNER_TEMP" MCP/server.py

# onefileにまとめたモジュールもWindowsと同じ基準で収録する。
python="$RUNNER_TEMP/mcp/bin/python"
python_license=$("$python" -c 'import sys; print(sys.base_prefix + "/LICENSE.txt")')
if [[ ! -s "$python_license" ]]; then
    version=$("$python" -c 'import platform; print(platform.python_version())')
    python_license="$RUNNER_TEMP/python-license.txt"
    curl -fsSL --retry 3 "https://raw.githubusercontent.com/python/cpython/v$version/LICENSE" -o "$python_license"
fi
"$python" MCP/CollectLicenses.py "$RUNNER_TEMP/mcp-build/ADAPT-IVE-MCP/Analysis-00.toc" \
    "$python_license" "$licenses/MCP.txt"

# 配置後のバイナリに対して内側から順に署名し、最後に.app全体の整合性を検証する。
while IFS= read -r -d '' library
do
    codesign --force --sign - "$library"
done < <(find "$contents/PlugIns" "$contents/Frameworks" -type f -name '*.dylib' -print0)
for framework in "$contents/Frameworks/"*.framework
do
    codesign --force --sign - "$framework"
done
codesign --force --sign - "$bin/ADAPT-IVE-MCP"
codesign --force --sign - "$bin/ADAPT-IVE-ReaderCheck"
codesign --force --sign - "$app"
codesign --verify --deep --strict --verbose=2 "$app"
