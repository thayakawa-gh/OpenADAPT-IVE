cmake_minimum_required(VERSION 3.20)
project(CMSFourLeptons LANGUAGES CXX)

# リポジトリ内では本体と同じSDKを使い、単独でも配布SDKのincludeを指定できるようにする。
set(IVE_PLUGIN_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../PluginSDK" CACHE PATH "Directory containing Reader.h and ReaderABI.h")
add_library(CMSFourLeptons SHARED Reader.cpp)
target_include_directories(CMSFourLeptons PRIVATE "${IVE_PLUGIN_SDK}")
target_compile_features(CMSFourLeptons PRIVATE cxx_std_20)
target_compile_options(CMSFourLeptons PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
set_property(TARGET CMSFourLeptons PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ユーザー用のWorkflowはplugins/readersを論理名で検索する。
# 単独で配布する場合は他の版を拾わないよう、同梱したライブラリを相対パスで指定する。
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/CMS.yaml" workflow)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS CMS.yaml)
string(REPLACE "Reader: CMSFourLeptons" "Reader: './$<TARGET_FILE_NAME:CMSFourLeptons>'" workflow "${workflow}")
set(demo "$<TARGET_FILE_DIR:CMSFourLeptons>")
file(GENERATE OUTPUT "${demo}/CMS.yaml" CONTENT "${workflow}")
file(GENERATE OUTPUT "${demo}/CMS.tsv" INPUT "${CMAKE_CURRENT_SOURCE_DIR}/CMS.tsv")
install(TARGETS CMSFourLeptons RUNTIME DESTINATION . LIBRARY DESTINATION .)
install(FILES CMS.tsv "${demo}/CMS.yaml" DESTINATION .)
install(FILES calculations/CMSPair.yaml DESTINATION calculations)
