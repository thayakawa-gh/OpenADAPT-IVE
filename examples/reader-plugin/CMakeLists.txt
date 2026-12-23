cmake_minimum_required(VERSION 3.20)
project(ExampleIVEReader LANGUAGES CXX)
# 配布SDKとリポジトリのどちらでも、サンプルから直接ビルドできるようにする。
set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
if(NOT EXISTS "${sdk}/ReaderABI.h")
    set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../PluginSDK")
endif()
set(IVE_PLUGIN_SDK "${sdk}" CACHE PATH "Directory containing Reader.h and ReaderABI.h")
add_library(ExampleIVEReader SHARED Reader.cpp)
target_include_directories(ExampleIVEReader PRIVATE "${IVE_PLUGIN_SDK}")
target_compile_features(ExampleIVEReader PRIVATE cxx_std_20)
target_compile_options(ExampleIVEReader PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
set_property(TARGET ExampleIVEReader PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:ExampleIVEReader>/example.workflow.yaml" CONTENT
"Version: 1\nName: XYZ points\nNodes:\n  - Id: Path\n    Type: FilePath\n    Inputs: []\n    EditOnOpen: true\n    Settings: {Path: '', FileFilter: 'XYZ (*.xyz);;All files (*)'}\n  - Id: Reader\n    Type: Reader\n    Inputs: [Path]\n    Settings: {Reader: '$<TARGET_FILE_NAME:ExampleIVEReader>'}\n  - Id: Draw\n    Type: Draw\n    Inputs: [Reader]\n    Settings: {Version: 1, Shape: 0, Layer: 0, Position: [x, y, z]}\n")

# 単一出力版と同じSDK・標準ライブラリだけで複数出力版も構築する。
add_library(ExampleIVEMultiReader SHARED MultiReader.cpp)
target_include_directories(ExampleIVEMultiReader PRIVATE "${IVE_PLUGIN_SDK}")
target_compile_features(ExampleIVEMultiReader PRIVATE cxx_std_20)
target_compile_options(ExampleIVEMultiReader PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
set_property(TARGET ExampleIVEMultiReader PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
