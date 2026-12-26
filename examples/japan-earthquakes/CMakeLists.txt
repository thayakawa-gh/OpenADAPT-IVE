cmake_minimum_required(VERSION 3.20)
project(JapanEarthquakes LANGUAGES CXX)

# リポジトリ内では本体と同じSDKを使い、単独でも配布SDKのincludeを指定できるようにする。
set(IVE_PLUGIN_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../PluginSDK" CACHE PATH "Directory containing Reader.h and ReaderABI.h")
add_library(JapanEarthquakes SHARED Reader.cpp)
target_include_directories(JapanEarthquakes PRIVATE "${IVE_PLUGIN_SDK}")
target_compile_features(JapanEarthquakes PRIVATE cxx_std_20)
target_compile_options(JapanEarthquakes PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
set_property(TARGET JapanEarthquakes PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ユーザー用のWorkflowはplugins/readersを論理名で検索する。
# 単独で配布する場合は他の版を拾わないよう、同梱したライブラリを相対パスで指定する。
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Japan.yaml" workflow)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS Japan.yaml)
string(REPLACE "Reader: JapanEarthquakes" "Reader: './$<TARGET_FILE_NAME:JapanEarthquakes>'" workflow "${workflow}")
set(demo "$<TARGET_FILE_DIR:JapanEarthquakes>")
file(GENERATE OUTPUT "${demo}/Japan.yaml" CONTENT "${workflow}")
foreach(data IN ITEMS Japan.tsv JapanCoastline.tsv)
    file(GENERATE OUTPUT "${demo}/${data}" INPUT "${CMAKE_CURRENT_SOURCE_DIR}/${data}")
endforeach()
install(TARGETS JapanEarthquakes RUNTIME DESTINATION . LIBRARY DESTINATION .)
install(FILES Japan.tsv JapanCoastline.tsv "${demo}/Japan.yaml" DESTINATION .)
