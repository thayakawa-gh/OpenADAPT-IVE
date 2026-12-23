. "$PSScriptRoot/tools.ps1"

# IVEが使用する3種類だけを生成する。テンプレートの実体化中はメモリ消費が大きいため並列数を抑える。
$config = (Resolve-Path IVE/PrebuiltParserConfig.cmake).Path.Replace('\', '/')
cmake -S OpenADAPT -B "$temp/parser" -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_INSTALL_PREFIX=$temp/openadapt-install" "-DPREBUILT_PARSER_CONFIG=$config" `
    -DENABLE_PREBUILT_PARSER=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_TEST=OFF -DBUILD_EXAMPLES=OFF `
    "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /EHsc /bigobj /utf-8"
cmake --build "$temp/parser" --parallel 2
cmake --install "$temp/parser" | Out-Null
