# server.pyは自身の一つ上のフォルダーからADAPT-IVE.exeを探す。ビルド先でも配布先と同じ配置にする。
get_target_property(ive_binary_dir IVE BINARY_DIR)
if(CMAKE_CONFIGURATION_TYPES)
    string(APPEND ive_binary_dir "/$<CONFIG>")
endif()
set(mcp_directory "${ive_binary_dir}/ADAPT-IVE-MCP")

# Python本体が見つかっても、別の仮想環境に入れたパッケージは参照できない。
# 本体をコンパイルする前に、配布と接続試験で実際に使うPythonの不足を知らせる。
execute_process(COMMAND "${Python3_EXECUTABLE}" -B -c "import PyInstaller; from mcp.server import MCPServer"
    RESULT_VARIABLE mcp_import_result ERROR_VARIABLE mcp_import_error)
if(NOT mcp_import_result EQUAL 0)
    message(FATAL_ERROR
        "Cannot import the MCP build dependencies with ${Python3_EXECUTABLE}.\n"
        "${mcp_import_error}\n"
        "Set Python3_EXECUTABLE to the Python environment with MCP/requirements.txt installed, "
        "or install the dependencies from the repository root in PowerShell:\n"
        "  & '${Python3_EXECUTABLE}' -m pip install -r MCP/requirements.txt\n"
        "To build without MCP, set IVE_BUILD_MCP=OFF.")
endif()

# 通常版のPython 3.15でabi3tの拡張を使うときは、Python本体の互換DLLも必要になる。
# 仮想環境には複製されないので、PyInstallerを実行するPythonの配置先から取得する。
set(mcp_binaries)
execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import sys; print(sys.base_prefix)"
    OUTPUT_VARIABLE python_base OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(WIN32 AND Python3_VERSION VERSION_GREATER_EQUAL 3.15)
    set(abi3t_compat "${python_base}/abi3t-compat/python3t.dll")
    if(EXISTS "${abi3t_compat}")
        list(APPEND mcp_binaries --add-binary "${abi3t_compat}:.")
    endif()
endif()

# Pythonの依存パッケージはビルド環境に用意し、配布先にはPyInstallerの生成物だけを渡す。
# IVE本体の再リンクだけではパッケージを作り直さない。
set(mcp_analysis "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/build/ADAPT-IVE-MCP/Analysis-00.toc")
add_custom_command(
    BYPRODUCTS "${mcp_analysis}"
    OUTPUT "${mcp_directory}/ADAPT-IVE-MCP.exe" "${mcp_directory}/_internal/base_library.zip"
    COMMAND "${Python3_EXECUTABLE}" -m PyInstaller --noconfirm --onedir --name ADAPT-IVE-MCP
        ${mcp_binaries}
        --distpath "${ive_binary_dir}"
        --workpath "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/build"
        --specpath "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
        "${CMAKE_CURRENT_SOURCE_DIR}/server.py"
    DEPENDS server.py requirements.txt
    COMMENT "Building the ADAPT-IVE MCP server"
    VERBATIM)

# Python本体と実際に取り込んだパッケージのライセンスをAboutからも参照できるようにする。
set(mcp_notices "${ive_binary_dir}/licenses/MCP.txt")
add_custom_command(
    OUTPUT "${mcp_notices}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/CollectLicenses.py"
        "${mcp_analysis}" "${python_base}/LICENSE.txt" "${mcp_notices}"
    DEPENDS CollectLicenses.py "${mcp_analysis}" "${mcp_directory}/ADAPT-IVE-MCP.exe" "${mcp_directory}/_internal/base_library.zip"
    VERBATIM)
add_custom_target(IVEMCP DEPENDS "${mcp_notices}")
install(FILES "${mcp_notices}" DESTINATION "${ive_install_directory}/licenses" COMPONENT MCP)
add_dependencies(IVE IVEMCP)

# Pythonランタイムと拡張モジュールの相対配置を維持する。
install(PROGRAMS "${mcp_directory}/ADAPT-IVE-MCP.exe" DESTINATION "${ive_install_directory}/ADAPT-IVE-MCP" COMPONENT MCP)
install(DIRECTORY "${mcp_directory}/_internal" DESTINATION "${ive_install_directory}/ADAPT-IVE-MCP" COMPONENT MCP)
