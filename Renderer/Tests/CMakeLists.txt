# 手動の描画検証用実行ファイルは従来通りビルド直下に置く。
add_executable(${PACKAGE_NAME}Test RenderingTest.cpp)
set_target_properties(${PACKAGE_NAME}Test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_compile_features(${PACKAGE_NAME}Test PRIVATE cxx_std_23)
target_compile_options(${PACKAGE_NAME}Test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4;/utf-8;/bigobj>)
target_link_libraries(${PACKAGE_NAME}Test PRIVATE Renderer)

add_executable(RendererPagedActorTest PagedActorTest.cpp)
set_target_properties(RendererPagedActorTest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")
target_compile_features(RendererPagedActorTest PRIVATE cxx_std_23)
target_compile_options(RendererPagedActorTest PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4;/utf-8;/bigobj>)
target_link_libraries(RendererPagedActorTest PRIVATE Renderer)
add_test(NAME RendererPagedActor COMMAND RendererPagedActorTest)
