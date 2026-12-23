find_package(Qt6 REQUIRED COMPONENTS Test)

# 本体の探索先にテスト用DLLやWorkflowを混ぜない。各試験はこのディレクトリを基準に探索する。
set(ive_binary_dir "${CMAKE_CURRENT_BINARY_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${ive_binary_dir}")
if(CMAKE_CONFIGURATION_TYPES)
    string(APPEND ive_binary_dir "/$<CONFIG>")
endif()
add_compile_options($<$<CXX_COMPILER_ID:MSVC>:/utf-8> $<$<CXX_COMPILER_ID:MSVC>:/bigobj>)

# テスト用の入力と保存処理だけをDLLにし、通常の探索・読込経路を通す。
foreach(plugin IN ITEMS Fixture Series)
    add_library(IVE${plugin} SHARED ${plugin}.cpp)
    target_link_libraries(IVE${plugin} PRIVATE IVEReaderSDK)
    set_target_properties(IVE${plugin} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${ive_binary_dir}/plugins/readers"
        LIBRARY_OUTPUT_DIRECTORY "${ive_binary_dir}/plugins/readers")
endforeach()
target_link_libraries(IVEFixture PRIVATE Qt6::Core)
add_custom_target(IVETestInputs DEPENDS IVEFixture IVESeries)
foreach(workflow IN ITEMS fixture series series-all)
    file(GENERATE OUTPUT "${ive_binary_dir}/workflows/${workflow}.yaml"
        INPUT "${CMAKE_CURRENT_SOURCE_DIR}/Data/${workflow}.yaml")
endforeach()

# 試験データへの絶対パスはテストの翻訳単位だけに渡し、本体には埋め込まない。
add_compile_definitions(IVE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# 本体をビルドせず個別のテストだけを実行するときにもQtを見つけられるようにする。
function(ive_add_test name timeout)
    add_test(NAME ${name} COMMAND ${ARGN})
    set_tests_properties(${name} PROPERTIES TIMEOUT ${timeout})
    if(WIN32)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endfunction()

# Core・設定・インスタンス間通信
foreach(test IN ITEMS Core Calculation Selection)
    add_executable(IVE${test}Test ${test}Test.cpp)
    target_compile_options(IVE${test}Test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4>)
    target_link_libraries(IVE${test}Test PRIVATE IVECore)
    ive_add_test(IVE${test} 60 IVE${test}Test)
endforeach()

add_dependencies(IVECoreTest IVETestInputs)

add_executable(IVESettingsTest SettingsTest.cpp)
target_link_libraries(IVESettingsTest PRIVATE IVECore)
ive_add_test(IVESettings 30 IVESettingsTest)

add_executable(IVEResourceFilesTest ResourceFilesTest.cpp)
target_link_libraries(IVEResourceFilesTest PRIVATE IVECore)
add_dependencies(IVEResourceFilesTest IVETestInputs)
ive_add_test(IVEResourceFiles 30 IVEResourceFilesTest)

add_executable(IVEInstancesTest InstancesTest.cpp ../Commands/Instances.cpp ../Application/UserDataTransfer.cpp)
target_link_libraries(IVEInstancesTest PRIVATE IVECore Qt6::Network)
target_include_directories(IVEInstancesTest PRIVATE "${PROJECT_SOURCE_DIR}")
target_compile_features(IVEInstancesTest PRIVATE cxx_std_23)
ive_add_test(IVEInstances 30 IVEInstancesTest)

# Workflowの構成・実行とEditorの操作
add_executable(IVEWorkflowModelTest WorkflowModelTest.cpp)
target_link_libraries(IVEWorkflowModelTest PRIVATE IVECore)
add_dependencies(IVEWorkflowModelTest IVETestInputs)
ive_add_test(IVEWorkflowModel 30 IVEWorkflowModelTest)

add_executable(IVEWorkflowTest WorkflowTest.cpp)
target_link_libraries(IVEWorkflowTest PRIVATE IVECore)
add_dependencies(IVEWorkflowTest IVETestInputs)
ive_add_test(IVEWorkflow 60 IVEWorkflowTest "${CMAKE_CURRENT_SOURCE_DIR}/Data/workflow/example.yaml")

add_executable(IVEWorkflowParametersTest WorkflowParametersTest.cpp)
target_link_libraries(IVEWorkflowParametersTest PRIVATE IVEWorkflowWidgets)
add_dependencies(IVEWorkflowParametersTest IVETestInputs)
ive_add_test(IVEWorkflowParameters 30 IVEWorkflowParametersTest)

foreach(test IN ITEMS WorkflowEditorSettings WorkflowInteraction)
    add_executable(IVE${test}Test ${test}Test.cpp)
    target_link_libraries(IVE${test}Test PRIVATE IVEWorkflowWidgets Qt6::Test)
    add_dependencies(IVE${test}Test IVETestInputs)
    ive_add_test(IVE${test} 45 IVE${test}Test)
endforeach()
ive_add_test(IVEWorkflowPainting 45 IVEWorkflowInteractionTest --edit-series)
set_tests_properties(IVEWorkflowPainting PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=2")

# Volumeの描画と動画の出力
add_executable(IVEVolumeWorkflowTest VolumeWorkflowTest.cpp)
target_link_libraries(IVEVolumeWorkflowTest PRIVATE IVEWorkflowWidgets Qt6::Widgets)
add_dependencies(IVEVolumeWorkflowTest IVETestInputs)
ive_add_test(IVEVolumeWorkflow 60 IVEVolumeWorkflowTest)

add_executable(IVEVolumeTest VolumeTest.cpp)
target_link_libraries(IVEVolumeTest PRIVATE IVECore Qt6::Widgets VTK::GUISupportQt)
vtk_module_autoinit(TARGETS IVEVolumeTest MODULES VTK::GUISupportQt VTK::RenderingVolumeOpenGL2)
add_dependencies(IVEVolumeTest IVETestInputs)
ive_add_test(IVEVolume 90 IVEVolumeTest)
ive_add_test(IVEVolumeGpu 90 IVEVolumeTest --render "${ive_binary_dir}/volume-render.png")

if(IVE_FFMPEG_EXECUTABLE)
    add_executable(IVEVideoTest VideoRecorderTest.cpp ../Application/VideoRecorder.cpp)
    target_include_directories(IVEVideoTest PRIVATE "${PROJECT_SOURCE_DIR}")
    target_compile_features(IVEVideoTest PRIVATE cxx_std_23)
    target_link_libraries(IVEVideoTest PRIVATE Qt6::Core Qt6::Gui)
    ive_add_test(IVEVideo 60 IVEVideoTest "${IVE_FFMPEG_EXECUTABLE}")
endif()

# ABI検証用DLLは同梱Readerの探索先から外し、試験ごとに対象のパスを渡す。
foreach(plugin IN ITEMS ReaderTestPlugin ReaderMultiTestPlugin)
    add_library(IVE${plugin} SHARED ${plugin}.cpp)
    target_link_libraries(IVE${plugin} PRIVATE IVEReaderSDK)
    set_target_properties(IVE${plugin} PROPERTIES
        MSVC_RUNTIME_LIBRARY MultiThreaded
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/plugins"
        PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/plugins")
endforeach()
target_compile_definitions(IVEReaderTestPlugin PRIVATE _ITERATOR_DEBUG_LEVEL=0)

# 同梱のSDK使用例と説明情報を持たない従来のDLLを同じコマンドで検証する。
add_library(IVEReaderExample SHARED "${PROJECT_SOURCE_DIR}/examples/reader-plugin/Reader.cpp")
target_link_libraries(IVEReaderExample PRIVATE IVEReaderSDK)
set_target_properties(IVEReaderExample PROPERTIES
    OUTPUT_NAME ExampleIVEReader
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/plugins")
ive_add_test(IVEReaderCheckCLI 30 "${CMAKE_COMMAND}"
    "-Dchecker=$<TARGET_FILE:IVEReaderCheck>" "-Dsample=$<TARGET_FILE:IVEReaderExample>"
    "-Dsingle=$<TARGET_FILE:IVEReaderTestPlugin>" "-Dmulti=$<TARGET_FILE:IVEReaderMultiTestPlugin>"
    "-Dpoints=${PROJECT_SOURCE_DIR}/examples/reader-plugin/points.xyz"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ReaderCheckTest.cmake")

add_executable(IVEReaderTest ReaderTest.cpp)
target_link_libraries(IVEReaderTest PRIVATE IVECore)
add_dependencies(IVEReaderTest IVETestInputs IVEReaderTestPlugin)
ive_add_test(IVEReaders 60 IVEReaderTest $<TARGET_FILE:IVEReaderTestPlugin>)

add_executable(IVEReaderCacheTest ReaderCacheTest.cpp)
target_link_libraries(IVEReaderCacheTest PRIVATE IVECore)
add_dependencies(IVEReaderCacheTest IVETestInputs IVEReaderTestPlugin)
ive_add_test(IVEReaderCache 30 IVEReaderCacheTest $<TARGET_FILE:IVEReaderTestPlugin>)

add_executable(IVEReaderOutputsTest ReaderOutputsTest.cpp)
target_link_libraries(IVEReaderOutputsTest PRIVATE IVEWorkflowWidgets Qt6::Test)
add_dependencies(IVEReaderOutputsTest IVEReaderMultiTestPlugin)
ive_add_test(IVEReaderOutputs 60 IVEReaderOutputsTest $<TARGET_FILE:IVEReaderMultiTestPlugin>)

# GUIの操作試験だけにテスト実装をリンクする。本体のビルドでQtも配置される。
add_executable(IVEGuiSmokeTest ../main.cpp GuiSmokeTest.cpp WorkflowWindowTest.cpp)
target_compile_definitions(IVEGuiSmokeTest PRIVATE IVE_GUI_SMOKE_TEST
    IVE_RUNTIME_DIR="${ive_resources}" IVE_READER_EXAMPLE="$<TARGET_FILE:IVEReaderExample>")
target_link_libraries(IVEGuiSmokeTest PRIVATE IVEApplication)
vtk_module_autoinit(TARGETS IVEGuiSmokeTest MODULES VTK::GUISupportQt)
add_dependencies(IVEGuiSmokeTest IVE IVEReaderExample IVETestInputs)
ive_add_test(IVEGuiSmoke 60 IVEGuiSmokeTest --smoke-test)

# Gnuplotを導入済みの環境では、実際のpngcairo出力とPlot Viewまで確認する。
# 未導入でもモデルの式評価・来歴・設定の試験には影響させない。
find_program(IVE_TEST_GNUPLOT NAMES gnuplot HINTS "$ENV{ProgramFiles}/gnuplot/bin")
if(IVE_TEST_GNUPLOT)
    set_property(TEST IVEGuiSmoke APPEND PROPERTY ENVIRONMENT "IVE_TEST_GNUPLOT=${IVE_TEST_GNUPLOT}")
endif()

if(WIN32)
    # 通常のインストール先には触れず、--prefixで展開した配布物だけで起動できることを確認する。
    set(install_prefix "${CMAKE_CURRENT_BINARY_DIR}/install")
    add_test(NAME IVEInstall COMMAND "${CMAKE_COMMAND}" --install "${CMAKE_BINARY_DIR}"
        --config $<CONFIG> --prefix "${install_prefix}")
    # 過去のインストールで残ったファイルと区別するため、今回の配置先を出力から検査する。
    set_tests_properties(IVEInstall PROPERTIES FIXTURES_SETUP InstalledIVE TIMEOUT 90
        FAIL_REGULAR_EXPRESSION "/plugins/readers/;/workflows/")
    add_test(NAME IVEInstalledLicenses COMMAND "${CMAKE_COMMAND}"
        "-Ddirectory=${install_prefix}/${ive_resource_directory}/licenses"
        "-Dwith_mcp=${IVE_BUILD_MCP}" "-Dqt_version=${Qt6_VERSION}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckLicenses.cmake")
    set_tests_properties(IVEInstalledLicenses PROPERTIES FIXTURES_REQUIRED InstalledIVE)
    add_test(NAME IVEInstalledSmoke COMMAND "${install_prefix}/${ive_install_directory}/$<TARGET_FILE_NAME:IVE>" --smoke-test)
    set_tests_properties(IVEInstalledSmoke PROPERTIES FIXTURES_REQUIRED InstalledIVE TIMEOUT 60)
    add_test(NAME IVEInstalledReaderCheck
        COMMAND "${install_prefix}/${ive_install_directory}/$<TARGET_FILE_NAME:IVEReaderCheck>"
            "$<TARGET_FILE:IVEReaderExample>" "${install_prefix}/${ive_install_directory}/SDK/Reader/examples/reader-plugin/points.xyz" --bpos 1)
    set_tests_properties(IVEInstalledReaderCheck PROPERTIES FIXTURES_REQUIRED InstalledIVE TIMEOUT 30)

    if(IVE_BUILD_MCP)
        # PyInstallerの生成物から、同じインストール先のADAPT-IVE.exeへ問い合わせる。
        add_test(NAME IVEInstalledMCP COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/InstalledMCPTest.py"
            "${install_prefix}/${ive_install_directory}/ADAPT-IVE-MCP/ADAPT-IVE-MCP.exe" "$<TARGET_FILE:IVEReaderExample>")
        set_tests_properties(IVEInstalledMCP PROPERTIES FIXTURES_REQUIRED InstalledIVE TIMEOUT 60)
        if(IVE_TEST_GNUPLOT)
            set_property(TEST IVEInstalledMCP APPEND PROPERTY ENVIRONMENT "ADAPT_GNUPLOT_PATH=${IVE_TEST_GNUPLOT}")
        endif()
    endif()

    # GUI試験は本体と別の場所にあるため、本体に配備したランタイムだけを追加する。
    set_tests_properties(IVEGuiSmoke PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=set:$ENV{SystemRoot}/System32;PATH=path_list_prepend:$<TARGET_FILE_DIR:IVE>;QT_PLUGIN_PATH=set:$<TARGET_FILE_DIR:IVE>;QT_QPA_PLATFORM_PLUGIN_PATH=unset:")
    # 配布物の試験では開発環境やビルド先のQtで配置漏れを補わない。
    set_tests_properties(IVEInstalledSmoke IVEInstalledReaderCheck PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=set:$ENV{SystemRoot}/System32;QT_PLUGIN_PATH=unset:;QT_QPA_PLATFORM_PLUGIN_PATH=unset:")
endif()

# 時間の閾値を持たない手動計測。通常のCTestとは分ける。
foreach(test IN ITEMS Performance DataPerformance)
    add_executable(IVE${test}Test ${test}Test.cpp)
    target_compile_options(IVE${test}Test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4>)
    target_link_libraries(IVE${test}Test PRIVATE IVECore)
endforeach()
