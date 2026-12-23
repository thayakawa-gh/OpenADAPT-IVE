find_package(Qt6 REQUIRED COMPONENTS Core Widgets OpenGLWidgets Network Svg)
find_package(VTK REQUIRED COMPONENTS GUISupportQt)
find_package(OpenADAPT REQUIRED)

# ヘッダだけのインストールでもfind_packageは成功する。別構成の古いlibを誤って使わないよう、
# 同じパッケージから必要な単体・Join用パーサがすべて公開されていることを確認する。
set(missing_parsers)
foreach(parser IN ITEMS DTree ConstJRR ConstJRRR)
    if(NOT TARGET OpenADAPT::Parser_${parser})
        list(APPEND missing_parsers "OpenADAPT::Parser_${parser}")
    endif()
endforeach()
if(missing_parsers)
    list(JOIN missing_parsers ", " missing_parsers)
    message(FATAL_ERROR
        "OpenADAPT at ${OpenADAPT_DIR} does not provide ${missing_parsers}.\n"
        "Build and install OpenADAPT with -DENABLE_PREBUILT_PARSER=ON "
        "-DPREBUILT_PARSER_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/PrebuiltParserConfig.cmake "
        "and set OpenADAPT_DIR to its installed cmake directory.")
endif()

find_package(RapidJSON CONFIG REQUIRED)
find_package(ryml CONFIG REQUIRED)

# Qt公式のnatvisを利用側へ伝え、実行ファイルとReader DLLのPDBへ埋め込む。
# NinjaでもVisual Studioの個人設定やQt VS Toolsの有無に依存させない。
add_library(IVEQtVisualizers INTERFACE)
if(MSVC)
    set(qt_natvis "${CMAKE_CURRENT_SOURCE_DIR}/../Visualizers/qt6.natvis")
    target_sources(IVEQtVisualizers INTERFACE "${qt_natvis}")
    if(NOT CMAKE_GENERATOR MATCHES "^Visual Studio")
        target_link_options(IVEQtVisualizers INTERFACE "/NATVIS:${qt_natvis}")
    endif()
    # 定義だけを変更した場合にも再リンクし、PDB内の表示規則を更新する。
    set_property(TARGET IVEQtVisualizers APPEND PROPERTY INTERFACE_LINK_DEPENDS "${qt_natvis}")
endif()

# QtNodesの開発用設定をIVE側のビルドには引き継がない。
include(FetchContent)
block()
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_TESTING OFF)
    set(BUILD_EXAMPLES OFF)
    set(BUILD_DOCS OFF)
    set(BUILD_SHARED_LIBS OFF)
    set(USE_QT6 ON)
    FetchContent_Declare(qtnodes
        GIT_REPOSITORY https://github.com/paceholder/nodeeditor.git
        GIT_TAG 7c6341a66a8e46b8988140b9e60d892b6a3560b3 # 3.0.16
        GIT_SUBMODULES ""
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(qtnodes)
endblock()

add_library(IVECore
    Core/ApplicationSettings.cpp Core/Yaml.cpp Core/DataSource.cpp Core/NativeJson.cpp Core/FileReaders.cpp
    Core/RenderPipeline.cpp Core/RenderIndex.cpp Core/RenderSettings.cpp Core/Expressions.cpp Core/ExpressionDefinitions.cpp Core/Find.cpp
    Calculation/Calculation.cpp Calculation/CalculationSelection.cpp Calculation/CalculationPreset.cpp Core/ResourcePaths.cpp
    Core/Extraction.cpp Core/FileWriters.cpp Core/DataInspection.cpp Core/ExpressionCatalog.cpp
    Plot/PlotData.cpp Plot/PlotPoints.cpp
    Workflow/Workflow.cpp Workflow/WorkflowDisplay.cpp Workflow/WorkflowModel.cpp Workflow/WorkflowSerialization.cpp Workflow/WorkflowStrings.cpp)
target_compile_features(IVECore PUBLIC cxx_std_23)
target_compile_definitions(IVECore PUBLIC QT_NO_KEYWORDS ADAPT_USE_RAPIDJSON)
target_compile_options(IVECore PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4;/utf-8;/bigobj>)
target_include_directories(IVECore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(IVECore
    PRIVATE VTK::fmt
    PUBLIC Renderer Qt6::Core Qt6::Gui OpenADAPT::Parser_DTree RapidJSON IVEQtVisualizers
    PRIVATE OpenADAPT::Parser_ConstJRR OpenADAPT::Parser_ConstJRRR ryml::ryml)

# macOS 26より前のlibc++には浮動小数点版のstd::from_charsがない。
# 該当するOpenADAPTのときだけビルド先に互換ヘッダを生成し、整数の変換と元のインストールは変更しない。
if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 26)
    get_target_property(openadapt_include OpenADAPT::OpenADAPT INTERFACE_INCLUDE_DIRECTORIES)
    set(json_header "${openadapt_include}/OpenADAPT/FileIO/Json.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${json_header}")
    file(READ "${json_header}" json_source)
    set(conversion "std::from_chars(s.data(), s.data() + s.size(), out)")
    string(FIND "${json_source}" "${conversion}" position)
    if(NOT position EQUAL -1)
        # VTK同梱版の名前空間マクロは、このヘッダの外へ持ち出さない。
        string(REPLACE "${conversion}" "fast_float::from_chars(s.data(), s.data() + s.size(), out)" json_source "${json_source}")
        set(compat "${CMAKE_CURRENT_BINARY_DIR}/macos-compat")
        file(CONFIGURE OUTPUT "${compat}/OpenADAPT/FileIO/Json.h"
            CONTENT "#include <vtkfast_float.h>\n${json_source}\n#undef fast_float\n" @ONLY)
        target_include_directories(IVECore BEFORE PUBLIC "${compat}")
        target_link_libraries(IVECore PUBLIC VTK::fast_float)
    endif()
endif()

# 4入力以上のJoinは、インストール済みのパーサが連続して揃う範囲で有効にする。
set(workflow_ranks 3)
set(join_parser ConstJRRR)
foreach(rank RANGE 4 10)
    string(APPEND join_parser "R")
    if(NOT TARGET OpenADAPT::Parser_${join_parser})
        break()
    endif()
    target_link_libraries(IVECore PRIVATE OpenADAPT::Parser_${join_parser})
    set(workflow_ranks ${rank})
endforeach()
set_property(SOURCE Workflow/Workflow.cpp Calculation/Calculation.cpp APPEND PROPERTY COMPILE_DEFINITIONS IVE_JOIN_INPUTS=${workflow_ranks})

add_library(IVEWorkflowWidgets STATIC
    Workflow/Editor/WorkflowEditor.cpp Workflow/Editor/WorkflowCommands.cpp Workflow/Editor/WorkflowCanvas.cpp Workflow/Editor/WorkflowControls.cpp
    Workflow/Editor/WorkflowParameters.cpp Workflow/Editor/DrawSettings.cpp Workflow/Editor/ExtractSettings.cpp Workflow/Editor/ReaderSettings.cpp
    Workflow/Editor/FilterSettings.cpp Workflow/Editor/JoinSettings.cpp Workflow/Editor/PlotSettings.cpp Workflow/Editor/CanvasSettings.cpp
    Workflow/Editor/ReferenceValuesEditor.cpp
    Widgets/ActorPropertyControls.cpp Widgets/ExpressionDefinitionsEditor.cpp Workflow/Editor/StringSettings.cpp
    Calculation/CalculationDialog.cpp Calculation/CalculationActionsEditor.cpp Calculation/CalculationSelectionEditor.cpp)
target_link_libraries(IVEWorkflowWidgets PUBLIC IVECore QtNodes::QtNodes Qt6::Widgets)
target_compile_options(IVEWorkflowWidgets PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8;/bigobj>)

# 本体とGUI回帰試験で同じウィンドウと埋め込みリソースを使い、二重にコンパイルしない。
add_library(IVEApplication OBJECT
    Application/MainWindow.cpp Application/MainWindowUi.cpp Application/MainWindowCamera.cpp Application/MainWindowAnchor.cpp Application/MainWindowCollections.cpp
    Application/MainWindowSettings.cpp Application/MainWindowSelection.cpp Application/MainWindowProperties.cpp Application/MainWindowRecording.cpp Application/UserDataDialog.cpp Application/UserDataTransfer.cpp Resources/Resources.qrc
    RawValueView/RawValueTree.cpp Plot/PlotView.cpp Application/InteractorStyle.cpp Application/VideoRecorder.cpp
    Application/MainWindowWorkflow.cpp Commands/WorkflowApi.cpp Application/MainWindowCalculate.cpp Commands/CalculationApi.cpp Commands/Instances.cpp Commands/ViewInspection.cpp)
set_target_properties(IVEApplication PROPERTIES AUTOMOC ON AUTORCC ON)
# アプリ本体とGUI試験の両方で同じ製品情報を参照する。
configure_file(Application/AppInfo.h.in generated/IVE/Application/AppInfo.h @ONLY)
target_include_directories(IVEApplication PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_options(IVEApplication PUBLIC $<$<CXX_COMPILER_ID:MSVC>:/W4;/utf-8;/bigobj>)
target_link_libraries(IVEApplication PUBLIC IVEWorkflowWidgets Qt6::Widgets Qt6::OpenGLWidgets Qt6::Network Qt6::Svg VTK::GUISupportQt)

add_executable(IVE main.cpp)
set_target_properties(IVE PROPERTIES OUTPUT_NAME "${IVE_APP_NAME}")
target_link_libraries(IVE PRIVATE IVEApplication)
vtk_module_autoinit(TARGETS IVEApplication IVE MODULES VTK::GUISupportQt)
if(APPLE)
    # 画面上ではalpha等の表記を維持し、Info.plistのバージョンは数値部分だけにする。
    string(REGEX MATCH "^[0-9]+[.][0-9]+[.][0-9]+" bundle_version "${IVE_APP_VERSION}")
    set_target_properties(IVE PROPERTIES
        MACOSX_BUNDLE ON
        MACOSX_BUNDLE_BUNDLE_NAME "${IVE_APP_NAME}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.openadapt.ive"
        MACOSX_BUNDLE_BUNDLE_VERSION "${bundle_version}"
        MACOSX_BUNDLE_LONG_VERSION_STRING "${IVE_APP_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${bundle_version}"
        MACOSX_BUNDLE_COPYRIGHT "${IVE_APP_COPYRIGHT}")
endif()

get_target_property(qtnodes_source QtNodes SOURCE_DIR)

# 配布物の配置はResourcePaths.cppの探索先に合わせる。Windowsでは構成ごとにQtのDLLを分ける。
if(WIN32)
    set(ive_install_directory "${IVE_APP_NAME}/$<CONFIG>")
elseif(APPLE)
    set(ive_install_directory "${IVE_APP_NAME}.app/Contents/MacOS")
else()
    include(GNUInstallDirs)
    set(ive_install_directory "${CMAKE_INSTALL_BINDIR}")
endif()

# macOSの署名対象となる実行コードとSDK等の資料を分け、ビルド先と配布先の配置を揃える。
set(ive_resources "$<TARGET_FILE_DIR:IVE>")
set(ive_resource_directory "${ive_install_directory}")
if(APPLE)
    set(ive_resources "$<TARGET_BUNDLE_CONTENT_DIR:IVE>/Resources")
    set(ive_resource_directory "${IVE_APP_NAME}.app/Contents/Resources")
endif()
file(GENERATE OUTPUT "${ive_resources}/licenses/QtNodes.rst" INPUT "${qtnodes_source}/LICENSE.rst")

# Readerの試験はGUIと別プロセスで行い、DLLの読込・検証は同じIVECoreに任せる。
add_executable(IVEReaderCheck ReaderCheck.cpp)
set_target_properties(IVEReaderCheck PROPERTIES OUTPUT_NAME "${IVE_APP_NAME}-ReaderCheck")
target_link_libraries(IVEReaderCheck PRIVATE IVECore)
target_compile_options(IVEReaderCheck PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4;/utf-8;/bigobj>)
install(TARGETS IVEReaderCheck RUNTIME DESTINATION "${ive_install_directory}")

# SDKの配布先と同梱する資料は、アプリケーションのインストール構成に合わせる。
block()
    include(DevelopmentKits.cmake)
endblock()
add_dependencies(IVE IVEReaderCheck IVEReaderKit IVEWorkflowKit)

# FFmpegは別プロセス。指定時だけ同梱し、通常はPATHまたは利用者設定から探す。
set(IVE_FFMPEG_EXECUTABLE "" CACHE FILEPATH "Optional FFmpeg executable to deploy next to IVE")
if(IVE_FFMPEG_EXECUTABLE)
    add_custom_command(TARGET IVE POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${IVE_FFMPEG_EXECUTABLE}" "$<TARGET_FILE_DIR:IVE>/"
        VERBATIM)
endif()

if(WIN32)
    # ビルド先から直接起動する場合にも開発環境のPATHに依存させない。
    add_custom_command(TARGET IVE POST_BUILD
        COMMAND $<TARGET_FILE:Qt6::windeployqt>
            --qtpaths $<TARGET_FILE:Qt6::qtpaths>
            $<IF:$<CONFIG:Debug>,--debug,--release>
            --compiler-runtime --no-translations
            $<TARGET_FILE:IVE>
        COMMENT "Deploying Qt runtime and plugins for IVE"
        VERBATIM)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/run-ive-$<CONFIG>.cmd" CONTENT
        "@echo off\n\"$<TARGET_FILE:IVE>\" %*\n")
endif()

if(APPLE)
    # 開発中に追加したReader、Workflowと個人設定は配布用の.appに含めない。
    install(DIRECTORY "$<TARGET_BUNDLE_DIR:IVE>" DESTINATION . USE_SOURCE_PERMISSIONS
        PATTERN "ADAPT-IVE.local.yaml" EXCLUDE
        PATTERN "Contents/PlugIns/readers" EXCLUDE
        PATTERN "Contents/Resources/workflows" EXCLUDE)
else()
    install(TARGETS IVE RUNTIME DESTINATION "${ive_install_directory}")
endif()
install(FILES "${qtnodes_source}/LICENSE.rst" DESTINATION "${ive_resource_directory}/licenses" RENAME QtNodes.rst)
if(IVE_FFMPEG_EXECUTABLE)
    install(PROGRAMS "${IVE_FFMPEG_EXECUTABLE}" DESTINATION "${ive_install_directory}")
endif()

if(WIN32)
    # ビルド先に残った試験用DLLや利用者の設定を拾わず、配布先へQtを直接展開する。
    # --prefixで変更されたインストール先は実行時に解決する。
    qt_generate_deploy_app_script(TARGET IVE OUTPUT_SCRIPT deploy_ive NO_TRANSLATIONS NO_COMPILER_RUNTIME)
    install(CODE "
        set(QT_DEPLOY_PREFIX \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${ive_install_directory}\")
        set(QT_DEPLOY_BIN_DIR .)
        include(\"${deploy_ive}\")
    ")
    # 再頒布可能パッケージを別途実行せずに済むよう、Release用のCRTをexeの隣に配置する。
    if(MSVC)
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
        include(InstallRequiredSystemLibraries)
        install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION "${ive_install_directory}"
            CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
    endif()
endif()

if(WIN32)
    # 通常のDebugビルドではPython環境を要求せず、配布用の構成にはMCPサーバーを同梱する。
    set(ive_mcp_default ON)
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(ive_mcp_default OFF)
    endif()
    option(IVE_BUILD_MCP "Build and install the IVE MCP server" ${ive_mcp_default})
    if(IVE_BUILD_MCP)
        # Visual Studioからの再構成では、シェルで有効化した仮想環境が引き継がれない場合がある。
        find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
        if(NOT Python3_FOUND)
            message(FATAL_ERROR
                "IVE_BUILD_MCP requires Python 3.10 or newer. Set Python3_EXECUTABLE in the CMake preset "
                "to the interpreter with MCP/requirements.txt installed, or use -DIVE_BUILD_MCP=OFF to omit MCP.")
        endif()
        add_subdirectory(../MCP MCP)
    endif()
endif()

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
