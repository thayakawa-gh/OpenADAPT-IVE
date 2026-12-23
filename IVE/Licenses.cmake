# ビルド先と配布物の両方で、ネットワークに接続せずにAboutから本文を読めるようにする。
set(ive_license_directory "${ive_resource_directory}/licenses")
set(ive_license_path "licenses")
if(APPLE)
    set(ive_license_path "../Resources/licenses")
elseif(NOT WIN32)
    # Linuxの共用bin直下に他のアプリと同名の文書を置かない。
    set(ive_license_directory "${CMAKE_INSTALL_DATADIR}/licenses/${IVE_APP_NAME}")
    file(RELATIVE_PATH ive_license_path "${CMAKE_INSTALL_FULL_BINDIR}"
        "${CMAKE_INSTALL_FULL_DATADIR}/licenses/${IVE_APP_NAME}")
endif()

function(ive_license source name)
    file(GENERATE OUTPUT "${ive_resources}/licenses/${name}.txt" INPUT "${source}")
    if(BUILD_TESTING)
        file(GENERATE OUTPUT "$<TARGET_FILE_DIR:IVEGuiSmokeTest>/licenses/${name}.txt" INPUT "${source}")
    endif()
    # macOSは署名する.app全体をinstallするので、個別に上書きしない。
    if(NOT APPLE)
        install(FILES "${source}" DESTINATION "${ive_license_directory}" RENAME "${name}.txt")
    endif()
endfunction()

set(notices "${PROJECT_SOURCE_DIR}/licenses")
ive_license("${PROJECT_SOURCE_DIR}/LICENSE" ADAPT-IVE)
ive_license("${qtnodes_source}/LICENSE.rst" QtNodes)
foreach(name IN ITEMS OpenADAPT VTK rapidyaml c4core ColorM GPL-3.0-only LGPL-3.0-only Qt-Third-Party)
    ive_license("${notices}/${name}.txt" "${name}")
endforeach()
if(WIN32)
    # windeployqtが配置するソフトウェアOpenGLの通知。
    ive_license("${notices}/Mesa.txt" Mesa)
endif()
string(REGEX MATCH "^[0-9]+[.][0-9]+" qt_series "${Qt6_VERSION}")
configure_file("${notices}/Qt.txt.in" generated/Qt.txt @ONLY)
ive_license("${CMAKE_CURRENT_BINARY_DIR}/generated/Qt.txt" Qt)

# VTK自身のBSD条項とは別に、使用したVTKパッケージのモジュール別通知をまとめる。
# VTKがシステム提供のLinuxではディストリビューションが別途管理している場合がある。
set(vtk_notices "${VTK_PREFIX_PATH}/share/licenses/VTK")
file(GLOB_RECURSE vtk_files CONFIGURE_DEPENDS RELATIVE "${vtk_notices}" "${vtk_notices}/*")
list(REMOVE_ITEM vtk_files Copyright.txt)
if(vtk_files)
    set(output "${CMAKE_CURRENT_BINARY_DIR}/generated/VTK-Third-Party.txt")
    file(WRITE "${output}" "VTK ${VTK_VERSION} - Third-party notices\n")
    foreach(name IN LISTS vtk_files)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${vtk_notices}/${name}")
        file(READ "${vtk_notices}/${name}" text)
        file(APPEND "${output}" "\n----- ${name} -----\n\n${text}\n")
    endforeach()
    ive_license("${output}" VTK-Third-Party)
elseif(WIN32 OR APPLE)
    message(FATAL_ERROR "Missing VTK third-party notices in ${vtk_notices}. Install the VTK license files before packaging.")
endif()
