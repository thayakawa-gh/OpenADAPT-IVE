cmake_minimum_required(VERSION 3.28)

set(PROJECT_NAME Renderer)
project(${PROJECT_NAME})

find_package(VTK REQUIRED COMPONENTS
    CommonCore CommonDataModel CommonExecutionModel CommonTransforms
    FiltersCore FiltersGeneral FiltersHybrid FiltersSources
    InteractionStyle
    RenderingCore RenderingOpenGL2 RenderingAnnotation RenderingLabel
    RenderingVolume RenderingVolumeOpenGL2
    IOExport
    OPTIONAL_COMPONENTS IOMovie)
find_package(OpenADAPT REQUIRED)

add_library(${PROJECT_NAME}
    "ThirdPartyExt/vtkInstancedPolyDataFilter.cpp" "Core/Renderer.cpp"
    "Interactor/InteractorStyle.cpp" "Interactor/CellLocator.cpp" "Interactor/Silhouette.cpp"
    "Actor/Actor.cpp" "Actor/Polygon.cpp" "Actor/Volume.cpp"
    "Actor/Glyph3D.cpp" "Actor/Line.cpp" "Actor/Delaunay2D.cpp"
    "Actor/Label2D.cpp" "Actor/Actor2D.cpp")
add_library(OpenADAPT-IVE::Renderer ALIAS ${PROJECT_NAME})

target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_23)
target_compile_options(${PROJECT_NAME} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4;/utf-8;/bigobj>)
#target_link_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Debug>:/DEBUG>)

target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(${PROJECT_NAME} PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
	$<INSTALL_INTERFACE:include/${PACKAGE_NAME}>)

target_link_libraries(${PROJECT_NAME} PUBLIC ${VTK_LIBRARIES} OpenADAPT::OpenADAPT)

vtk_module_autoinit(
    TARGETS ${PROJECT_NAME}
    MODULES ${VTK_LIBRARIES})

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
