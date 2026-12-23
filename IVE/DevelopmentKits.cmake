# ビルド先と配布先の両方で、実行ファイルを基準に同じ開発資料を参照する。
# 開発中のDLLや一時ファイルを拾わないように配布対象を列挙する。
get_target_property(sdk_directory IVEReaderSDK SOURCE_DIR)
set(reader_sdk "SDK/Reader")
set(headers ReaderABI.h Reader.h WriterABI.h Writer.h)
set(documents README.md DevelopmentGuide.md)
set(samples CMakeLists.txt Reader.cpp MultiReader.cpp points.xyz)
list(TRANSFORM headers PREPEND "${sdk_directory}/")
list(TRANSFORM documents PREPEND "${sdk_directory}/")
list(TRANSFORM samples PREPEND "${PROJECT_SOURCE_DIR}/examples/reader-plugin/")
set(destination "${ive_resources}/${reader_sdk}")
add_custom_target(IVEReaderKit
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${destination}/include" "${destination}/examples/reader-plugin"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${headers} "${destination}/include"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${documents} "${destination}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${samples} "${destination}/examples/reader-plugin"
    VERBATIM)
install(FILES ${headers} DESTINATION "${ive_resource_directory}/${reader_sdk}/include")
install(FILES ${documents} DESTINATION "${ive_resource_directory}/${reader_sdk}")
install(FILES ${samples} DESTINATION "${ive_resource_directory}/${reader_sdk}/examples/reader-plugin")

# Readerと対になるWorkflowの手引きは、本体のバージョンに合わせて配置する。
set(workflow_guide "${CMAKE_CURRENT_SOURCE_DIR}/Workflow/DevelopmentGuide.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/Workflow/Expression.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/Workflow/Calculation.md" "${CMAKE_CURRENT_SOURCE_DIR}/Workflow/Usage.md")
set(workflow_sdk "${ive_resources}/SDK/Workflow")
add_custom_target(IVEWorkflowKit
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${workflow_sdk}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${workflow_guide} "${workflow_sdk}"
    VERBATIM)
install(FILES ${workflow_guide} DESTINATION "${ive_resource_directory}/SDK/Workflow")
