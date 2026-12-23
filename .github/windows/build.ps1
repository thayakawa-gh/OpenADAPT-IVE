. "$PSScriptRoot/tools.ps1"

# 個人のプリセットを使用せず、Release用にインストールした依存先とMCPのPythonを明示する。
$build = "$temp/ive"
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_SCAN_FOR_MODULES=OFF `
    "-DCMAKE_INSTALL_PREFIX=$temp/install" "-DOpenADAPT_DIR=$temp/openadapt-install/cmake" `
    "-DCMAKE_PREFIX_PATH=$qt;$deps/vtk;$deps/ryml" "-DPython3_EXECUTABLE=$temp/mcp/Scripts/python.exe" `
    -DIVE_BUILD_MCP=ON -DBUILD_TESTING=ON
cmake --build $build --parallel 3 --target IVE IVECoreTest IVECalculationTest IVESelectionTest IVEReaderTest
ctest --test-dir $build --output-on-failure --no-tests=error -R '^IVE(Core|Calculation|Selection|Readers)$'
cmake --install $build

# 生成物と試験用DLLを分け、展開先が直接ADAPT-IVEフォルダになるようにする。
$release = "$temp/install/ADAPT-IVE/Release"
cmake -E copy_directory $release "$temp/ADAPT-IVE"
tar.exe -a -cf "$temp/candidate.zip" -C $temp ADAPT-IVE
