cmake_minimum_required(VERSION 3.20)
project(GermanyFlights LANGUAGES CXX)

# リポジトリ内では本体と同じSDKを使い、単独でも配布SDKのincludeを指定できるようにする。
set(IVE_PLUGIN_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../PluginSDK" CACHE PATH "Directory containing Reader.h and ReaderABI.h")
add_library(GermanyFlights SHARED Reader.cpp)
target_include_directories(GermanyFlights PRIVATE "${IVE_PLUGIN_SDK}")
target_compile_features(GermanyFlights PRIVATE cxx_std_20)
target_compile_options(GermanyFlights PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
set_property(TARGET GermanyFlights PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ユーザー用のWorkflowはplugins/readersを論理名で検索する。
# 単独で配布する場合は他の版を拾わないよう、同梱したライブラリを相対パスで指定する。
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Germany.yaml" workflow)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS Germany.yaml)
string(REPLACE "Reader: GermanyFlights" "Reader: './$<TARGET_FILE_NAME:GermanyFlights>'" workflow "${workflow}")
set(demo "$<TARGET_FILE_DIR:GermanyFlights>")
file(GENERATE OUTPUT "${demo}/Germany.yaml" CONTENT "${workflow}")
file(GENERATE OUTPUT "${demo}/Germany.tsv" INPUT "${CMAKE_CURRENT_SOURCE_DIR}/Germany.tsv")
install(TARGETS GermanyFlights RUNTIME DESTINATION . LIBRARY DESTINATION .)
install(FILES Germany.tsv "${demo}/Germany.yaml" DESTINATION .)
