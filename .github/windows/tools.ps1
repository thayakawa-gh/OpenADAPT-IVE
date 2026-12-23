# 各ステップは別のPowerShellで実行される。Ninjaとclが同じx64環境を使うようにする。
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -version '[17.0,18.0)' -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) {
    throw 'MSVC x64 build tools not found.'
}
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
$PSNativeCommandUseErrorActionPreference = $true

# CMakeに渡すパスと、キャッシュ対象のインストール先を統一する。
$temp = $env:RUNNER_TEMP.Replace('\', '/')
$deps = "$temp/deps"
$qt = "$deps/qt/$env:QT_VERSION/msvc2022_64"
