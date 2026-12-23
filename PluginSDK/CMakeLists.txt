# プラグインはIVE本体やQtにリンクせず、公開ヘッダーだけでビルドできる。
add_library(IVEReaderSDK INTERFACE)
target_include_directories(IVEReaderSDK INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(IVEReaderSDK INTERFACE cxx_std_20)
