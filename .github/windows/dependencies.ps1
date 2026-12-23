. "$PSScriptRoot/tools.ps1"

# Qtは動的リンクし、配布時に必要なランタイムだけをwindeployqtで配置する。
aqt install-qt windows desktop $env:QT_VERSION win64_msvc2022_64 --outputdir "$deps/qt"
if (!(Test-Path "$qt/bin/windeployqt.exe")) {
    throw "Missing windeployqt in $qt"
}

# macOSと同じリビジョンを使い、ライブラリごとに独立した場所へ静的ライブラリをインストールする。
function Install-IveLibrary([string]$name, [string[]]$options) {
    cmake -S "$temp/$name" -B "$temp/$name-build" -G Ninja -DCMAKE_BUILD_TYPE=Release `
        "-DCMAKE_INSTALL_PREFIX=$deps/$name" "-DCMAKE_PREFIX_PATH=$qt" -DCMAKE_INSTALL_LIBDIR=lib `
        -DBUILD_SHARED_LIBS=OFF @options
    cmake --build "$temp/$name-build" --parallel 4
    cmake --install "$temp/$name-build" | Out-Null
}

git clone --depth 1 --branch v0.10.0 --recurse-submodules --shallow-submodules https://github.com/biojppm/rapidyaml.git "$temp/ryml"
if ((git -C "$temp/ryml" rev-parse HEAD) -ne '653eac9741c7728f2a87435b981737894149e002') {
    throw 'Unexpected rapidyaml revision.'
}
Install-IveLibrary ryml @('-DRYML_BUILD_TESTS=OFF', '-DRYML_BUILD_BENCHMARKS=OFF')

# VTKのビルド時間と作業領域を抑えるため、RendererとQt連携で必要なモジュールを指定する。
New-Item -ItemType Directory -Force -Path "$temp/vtk" | Out-Null
curl.exe -fsSL --retry 3 https://codeload.github.com/Kitware/VTK/tar.gz/f49a1dbafa60b58ef22f6292ec58370453162192 -o "$temp/vtk.tar.gz"
tar.exe -xf "$temp/vtk.tar.gz" -C "$temp/vtk" --strip-components=1
$modules = @(
    'CommonCore', 'CommonDataModel', 'CommonExecutionModel', 'CommonTransforms',
    'FiltersCore', 'FiltersGeneral', 'FiltersHybrid', 'FiltersSources', 'InteractionStyle',
    'RenderingCore', 'RenderingOpenGL2', 'RenderingAnnotation', 'RenderingLabel',
    'RenderingVolume', 'RenderingVolumeOpenGL2', 'IOExport', 'GUISupportQt'
)
$options = @(
    '-DVTK_QT_VERSION=6', '-DVTK_BUILD_TESTING=OFF', '-DVTK_BUILD_EXAMPLES=OFF', '-DVTK_WRAP_PYTHON=OFF',
    '-DVTK_GROUP_ENABLE_StandAlone=DONT_WANT', '-DVTK_GROUP_ENABLE_Rendering=DONT_WANT',
    '-DVTK_GROUP_ENABLE_Qt=DONT_WANT', '-DVTK_SMP_IMPLEMENTATION_TYPE=STDThread'
)
$options += $modules | ForEach-Object { "-DVTK_MODULE_ENABLE_VTK_$_=YES" }
Install-IveLibrary vtk $options
