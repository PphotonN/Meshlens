cmake_minimum_required(VERSION 3.24)
# The only place the version is set: exe/dll resources and the settings popup take it from here.
project(Meshlens VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: no VC++ redistributable needed on the target machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
add_compile_options(/MP)
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)

set(TP ${CMAKE_SOURCE_DIR}/third_party)

# ---------------- dependencies ----------------
# Pinned versions, downloaded at configure time. A copy in third_party/<name> (not in git)
# is used instead when present, e.g. for offline builds. glad is generated code kept in git.
include(FetchContent)
macro(ml_dep name url hash)
  if(EXISTS "${TP}/${name}/LICENSE" OR EXISTS "${TP}/${name}/LICENSE.txt" OR EXISTS "${TP}/${name}/LICENSE.md")
    set(${name}_SRC "${TP}/${name}")
  else()
    FetchContent_Declare(${name} URL ${url} URL_HASH SHA256=${hash}
      SOURCE_SUBDIR _not_a_cmake_project_ DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(${name})
    set(${name}_SRC "${${name}_SOURCE_DIR}")
  endif()
endmacro()
ml_dep(assimp https://github.com/assimp/assimp/archive/refs/tags/v6.0.2.tar.gz
       d1822d9a19c9205d6e8bc533bf897174ddb360ce504680f294170cc1d6319751)
ml_dep(glfw https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz
       c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01)
# Dear ImGui, docking branch
ml_dep(imgui https://github.com/ocornut/imgui/archive/59cd7cafc206d694cc0564d440778af9940ab4be.tar.gz
       a06d8b08e0c7d7b69ddea6948b979aa409b00d201346bbaeefd2552613d5023a)
ml_dep(stb https://github.com/nothings/stb/archive/21866938dc8288aec83f31bb02e655a0d3847cd7.tar.gz
       53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c)

# ---------------- Assimp (importers only) ----------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL_PDB OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_DRACO OFF CACHE BOOL "" FORCE)
set(ASSIMP_INJECT_DEBUG_POSTFIX OFF CACHE BOOL "" FORCE)
set(USE_STATIC_CRT ON CACHE BOOL "" FORCE)
add_subdirectory(${assimp_SRC} ${CMAKE_BINARY_DIR}/third_party/assimp EXCLUDE_FROM_ALL)

# ---------------- GLFW ----------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${glfw_SRC} ${CMAKE_BINARY_DIR}/third_party/glfw EXCLUDE_FROM_ALL)

# ---------------- glad + imgui ----------------
add_library(glad STATIC ${TP}/glad/src/glad.c)
target_include_directories(glad PUBLIC ${TP}/glad/include)

add_library(imgui STATIC
  ${imgui_SRC}/imgui.cpp ${imgui_SRC}/imgui_draw.cpp ${imgui_SRC}/imgui_tables.cpp
  ${imgui_SRC}/imgui_widgets.cpp ${imgui_SRC}/imgui_demo.cpp
  ${imgui_SRC}/backends/imgui_impl_glfw.cpp ${imgui_SRC}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SRC} ${imgui_SRC}/backends)
target_link_libraries(imgui PUBLIC glfw)

# ---------------- shared core ----------------
add_library(mlcore STATIC src/core/Import.cpp src/core/Image.cpp)
target_include_directories(mlcore PUBLIC src/core ${stb_SRC})
target_link_libraries(mlcore PUBLIC assimp)

# ---------------- viewer ----------------
add_executable(Meshlens WIN32
  src/viewer/main.cpp src/viewer/Scene.cpp src/viewer/Renderer.cpp
  src/viewer/UI.cpp src/viewer/Textures.cpp src/viewer/Assoc.cpp src/viewer/app.rc)
configure_file(src/Version.h.in ${CMAKE_BINARY_DIR}/generated/Version.h @ONLY)
target_include_directories(Meshlens PRIVATE src/viewer ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(Meshlens PRIVATE mlcore imgui glad glfw opengl32 comdlg32 shell32 shlwapi dwmapi)

# ---------------- Explorer thumbnail provider ----------------
add_library(MeshlensThumb SHARED
  src/thumb/ThumbProvider.cpp src/thumb/SoftRaster.cpp src/thumb/ThumbProvider.def)
target_link_libraries(MeshlensThumb PRIVATE mlcore shlwapi)
target_compile_options(MeshlensThumb PRIVATE /EHa)

# ---------------- CLI for testing thumbnails ----------------
add_executable(MeshlensThumbTest src/thumb/ThumbTest.cpp)
target_link_libraries(MeshlensThumbTest PRIVATE mlcore shlwapi ole32)
add_dependencies(MeshlensThumbTest MeshlensThumb)

foreach(t mlcore Meshlens MeshlensThumb MeshlensThumbTest imgui)
  target_compile_options(${t} PRIVATE /utf-8 /W3)
endforeach()
