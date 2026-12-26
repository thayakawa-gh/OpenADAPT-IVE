. "$PSScriptRoot/tools.ps1"

# ZIP内のSDKだけで外部Readerをビルドし、別の場所に展開した本体から読み込む。
$directory = "$temp/Relocated app"
Expand-Archive -LiteralPath "$temp/candidate.zip" -DestinationPath $directory -Force
$bin = "$directory/ADAPT-IVE"
$sample = "$bin/SDK/Reader/examples/reader-plugin"
cmake -S $sample -B "$temp/reader" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$temp/reader" --target ExampleIVEReader
$reader = "$temp/reader/ExampleIVEReader.dll"
cmake "-Ddirectory=$bin/licenses" "-Dqt_version=$env:QT_VERSION" -Dwith_mcp=ON -P IVE/Tests/CheckLicenses.cmake

# 展開した配布SDKを使って3つのデモをまとめて構築する。本体のZIPには追加しない。
cmake -S examples -B "$temp/demo-build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_SCAN_FOR_MODULES=OFF `
    "-DIVE_PLUGIN_SDK=$bin/SDK/Reader/include" "-DCMAKE_INSTALL_PREFIX=$temp/demos"
cmake --build "$temp/demo-build" --parallel 3
cmake --install "$temp/demo-build"
tar.exe -a -cf "$temp/demos.zip" -C "$temp/demos" plugins workflows calculations ReaderLicense.txt

# 検証専用のPythonを除いて、開発ツールや外部のQtを参照しない。
$client = (Get-Command python.exe).Source
$env:PATH = "$env:SystemRoot\System32"
$env:QT_PLUGIN_PATH = $null
$env:QT_QPA_PLATFORM_PLUGIN_PATH = $null
$env:IVE_USER_DATA_DIR = "$temp/Smoke"

# GPUのないVMでは同梱のMesaを使う。これらの環境変数は配布物に設定しない。
$env:QT_OPENGL = 'software'
$env:MESA_GL_VERSION_OVERRIDE = '3.3'
$env:MESA_GLSL_VERSION_OVERRIDE = '330'
$startup = & "$bin/ADAPT-IVE.exe" --smoke-test | Out-String
if ($startup -notmatch 'IVE startup smoke test passed') {
    throw "ADAPT-IVE failed to start: $startup"
}
& "$bin/ADAPT-IVE-ReaderCheck.exe" $reader "$sample/points.xyz" --bpos 1
& $client IVE/Tests/InstalledDemosTest.py $bin "$temp/demos.zip"
& $client IVE/Tests/InstalledMCPTest.py "$bin/ADAPT-IVE-MCP/ADAPT-IVE-MCP.exe" $reader

# 展開して検証したZIPをそのまま成果物にし、バージョンは本体のCMake設定から取得する。
$match = Select-String -Path CMakeLists.txt -Pattern '^set\(IVE_APP_VERSION "([\w.-]+)"\)$'
$version = $match.Matches[0].Groups[1].Value
$package = "ADAPT-IVE-$version-Windows-x64"
Copy-Item -LiteralPath "$temp/candidate.zip" -Destination "$temp/$package.zip" -Force
"package=$package" >> $env:GITHUB_OUTPUT
$hash = (Get-FileHash -LiteralPath "$temp/$package.zip" -Algorithm SHA256).Hash
"$package.zip verified, SHA256: $hash" >> $env:GITHUB_STEP_SUMMARY
$demos = "ADAPT-IVE-Demos-$version-Windows-x64"
Move-Item -LiteralPath "$temp/demos.zip" -Destination "$temp/$demos.zip" -Force
"demos=$demos" >> $env:GITHUB_OUTPUT
$hash = (Get-FileHash -LiteralPath "$temp/$demos.zip" -Algorithm SHA256).Hash
"$demos.zip verified, SHA256: $hash" >> $env:GITHUB_STEP_SUMMARY

"Qt $env:QT_VERSION (LGPLv3) corresponding source" >> $env:GITHUB_STEP_SUMMARY
Get-Content "$bin/licenses/Qt.txt" | Where-Object { $_ -match '^https://download.qt.io/.*/submodules/' } |
    ForEach-Object { "- $_" >> $env:GITHUB_STEP_SUMMARY }
