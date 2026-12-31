cmake_minimum_required(VERSION 3.14)
project(sxwnl-cpp VERSION 1.1.0 LANGUAGES CXX C)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_VERBOSE_MAKEFILE on)

option(SXWNL_BUILD_GUI "Build the ImGui + OpenGL 3D solar-system GUI" OFF)
option(SXWNL_BUILD_TESTS "Build console applications and regression tests" ON)

if (MSVC)
  add_compile_options("/utf-8")
  add_compile_definitions(WIN32 NOMINMAX _CRT_SECURE_NO_WARNINGS)
elseif (MINGW)
  add_compile_options(-finput-charset=UTF-8 -fexec-charset=UTF-8)
  add_compile_definitions(WIN32)
elseif (CYGWIN)
  add_compile_options(-w -fexceptions)
else()
  add_compile_options(-w -fexceptions)
endif()

# ----------------------------------------------------------------------------
# Astronomical engine as a reusable static library (shared by test1 and GUI)
# ----------------------------------------------------------------------------
file(GLOB CORE_SRCS
  "${PROJECT_SOURCE_DIR}/eph/*.cpp"
  "${PROJECT_SOURCE_DIR}/lunar/*.cpp"
  "${PROJECT_SOURCE_DIR}/mylib/*.cpp"
)
add_library(sxwnl_core STATIC ${CORE_SRCS})
target_include_directories(sxwnl_core PUBLIC
  ${PROJECT_SOURCE_DIR}/eph
  ${PROJECT_SOURCE_DIR}/lunar
  ${PROJECT_SOURCE_DIR}/mylib
)
# The engine is C++11; keep it lenient so the C++17 GUI can still link it.
set_target_properties(sxwnl_core PROPERTIES CXX_STANDARD 11)

# ----------------------------------------------------------------------------
# Original console test executable (unchanged behaviour)
# ----------------------------------------------------------------------------
if (SXWNL_BUILD_TESTS)
  add_executable(test1 test/test1.cpp)
  target_link_libraries(test1 PRIVATE sxwnl_core)
  add_executable(eclipse_test test/eclipse_test.cpp)
  target_link_libraries(eclipse_test PRIVATE sxwnl_core)
  add_test(NAME eclipse_core COMMAND eclipse_test)
  add_executable(sky_view_test test/sky_view_test.cpp)
  target_link_libraries(sky_view_test PRIVATE sxwnl_core)
  add_test(NAME sky_view COMMAND sky_view_test)

  # Almanac harnesses. These print records for tools/check_huangli.js and
  # tools/check_ganzhi.js to diff against lunar-javascript; they are not
  # self-checking, so they are built but not registered with ctest.
  add_executable(huangli_test test/huangli_test.cpp)
  target_link_libraries(huangli_test PRIVATE sxwnl_core)
  add_executable(ganzhi_test test/ganzhi_test.cpp)
  target_link_libraries(ganzhi_test PRIVATE sxwnl_core)
  add_executable(moonphase_test test/moonphase_test.cpp)
  # gui/mesh_frames.h only: header-only, no GL, so the mesh-frame constants can
  # be checked without a GUI build.
  target_include_directories(moonphase_test PRIVATE "${PROJECT_SOURCE_DIR}/gui")
  add_test(NAME moonphase_geometry COMMAND moonphase_test)
  if (MINGW)
    # The checker scripts spawn these from node, which does not carry the
    # toolchain DLL directory on PATH.
    target_link_options(huangli_test PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_options(ganzhi_test PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_options(moonphase_test PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_executable(time_control_test test/time_control_test.cpp gui/scene.cpp)
  target_link_libraries(time_control_test PRIVATE sxwnl_core)
  add_test(NAME time_control COMMAND time_control_test)
  add_executable(ground_scene_test test/ground_scene_test.cpp)
  target_include_directories(ground_scene_test PRIVATE "${PROJECT_SOURCE_DIR}/gui")
  add_test(NAME ground_scene COMMAND ground_scene_test)
  add_executable(hipparcos_test test/hipparcos_test.cpp gui/star_catalog.cpp gui/hipparcos_data.cpp)
  target_include_directories(hipparcos_test PRIVATE "${PROJECT_SOURCE_DIR}/gui")
  add_test(NAME hipparcos_catalog COMMAND hipparcos_test)
  if (MINGW)
    target_link_options(test1 PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_options(eclipse_test PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_options(time_control_test PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_options(ground_scene_test PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  if (CYGWIN)
    add_custom_command(TARGET test1 POST_BUILD
      COMMAND bash ${PROJECT_SOURCE_DIR}/copy_cygdlls.sh
              "$<TARGET_FILE:test1>"
              "$<TARGET_FILE_DIR:test1>"
      COMMENT "拷贝 Cygwin 运行时 DLL 到输出目录")
  endif()
endif()

# ----------------------------------------------------------------------------
# GUI: Dear ImGui + GLFW + GLEW + OpenGL  (desktop)
#      Dear ImGui + GLFW emulation + WebGL2  (Emscripten / WebAssembly)
# ----------------------------------------------------------------------------
if (SXWNL_BUILD_GUI)
  include(FetchContent)

  # --- Dear ImGui (pinned docking release; the docking branch moves) ---
  # ImGuiCol_TabActive was renamed to ImGuiCol_TabSelected in 1.90.9; 1.93.1
  # commented the old alias out, which broke GUI builds that tracked docking.
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.93.1-docking
    GIT_SHALLOW ON)

  # --- STB image loader (header-only, no CMakeLists in stb repo) ---
  # Same commit the Android build already pins, so desktop/web/APK stay aligned.
  FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 2c980bb59875b0d32144a71867fbdebb2f77cd20)
  FetchContent_GetProperties(stb)
  if(NOT stb_POPULATED)
    FetchContent_Populate(stb)
  endif()

  file(GLOB GUI_SRCS "${PROJECT_SOURCE_DIR}/gui/*.cpp")
  if (NOT EMSCRIPTEN)
    list(FILTER GUI_SRCS EXCLUDE REGEX "texture_loader\\.cpp$")
  endif()

  if (EMSCRIPTEN)
    # --------------------------------------------------------------------
    # WebAssembly: the browser supplies GLFW (-sUSE_GLFW=3) and WebGL2
    # (GLES3 headers via gui/gles/gl_compat.h), so no glad / real GLFW /
    # OpenGL::GL are needed.
    #
    # Do NOT --preload-file the whole resources/ tree. That produced a
    # ~100MB .data blob of already-compressed JPEG/PNG that xz cannot
    # shrink and that blocked first paint. Textures are fetched per-URL
    # (browser decode → WebGL). Fonts are written into MEMFS by the
    # shell's preRun before main() so ImFontAtlas::Build() still sees them.
    # --------------------------------------------------------------------
    FetchContent_MakeAvailable(imgui)

    add_library(imgui STATIC
      ${imgui_SOURCE_DIR}/imgui.cpp
      ${imgui_SOURCE_DIR}/imgui_draw.cpp
      ${imgui_SOURCE_DIR}/imgui_tables.cpp
      ${imgui_SOURCE_DIR}/imgui_widgets.cpp
      ${imgui_SOURCE_DIR}/imgui_demo.cpp
      ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
      ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
    target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3=1)
    target_include_directories(imgui PUBLIC
      ${imgui_SOURCE_DIR}
      ${imgui_SOURCE_DIR}/backends)

    add_executable(sxwnl_gui ${GUI_SRCS})
    target_compile_definitions(sxwnl_gui PRIVATE
      SXWNL_USE_GLES=1
      SXWNL_WEB_ASSET_PREFIX="resources/v1/")
    target_include_directories(sxwnl_gui PRIVATE ${stb_SOURCE_DIR})
    target_link_libraries(sxwnl_gui PRIVATE sxwnl_core imgui)
    set_target_properties(sxwnl_gui PROPERTIES SUFFIX ".html")

    set(SXWNL_WEB_SHELL "${PROJECT_SOURCE_DIR}/web/shell.html")
    target_link_options(sxwnl_gui PRIVATE
      "-sUSE_GLFW=3"
      "-sFULL_ES3=1"
      "-sMIN_WEBGL_VERSION=2"
      "-sMAX_WEBGL_VERSION=2"
      "-sALLOW_MEMORY_GROWTH=1"
      "-sFORCE_FILESYSTEM=1"
      "-sNO_EXIT_RUNTIME=1"
      "-sENVIRONMENT=web"
      "-fexceptions"
      "SHELL:-sEXPORTED_FUNCTIONS=['_main','_sxwnl_on_texture_loaded','_sxwnl_on_file_loaded']"
      "SHELL:-sEXPORTED_RUNTIME_METHODS=['ccall','FS']"
      "SHELL:--shell-file ${SXWNL_WEB_SHELL}")
  else()
    # --- GLFW (window / input / GL context) ---
    set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)
    # Disable Wayland: requires wayland-scanner at build time which is not
    # always installed; X11 works everywhere including SSH/MobaXterm forwarding.
    set(GLFW_BUILD_WAYLAND  OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_X11      ON  CACHE BOOL "" FORCE)
    FetchContent_Declare(glfw
      GIT_REPOSITORY https://github.com/glfw/glfw.git
      GIT_TAG 3.4
      GIT_SHALLOW ON)

    find_package(OpenGL REQUIRED)

    # --- GLAD (vendored, pre-generated for GL 3.3 core; no Python / codegen) ---
    add_library(glad STATIC
      ${PROJECT_SOURCE_DIR}/gui/third_party/glad/src/glad.c)
    target_include_directories(glad PUBLIC
      ${PROJECT_SOURCE_DIR}/gui/third_party/glad/include)
    target_link_libraries(glad PUBLIC OpenGL::GL)

    FetchContent_MakeAvailable(glfw imgui)

    # ImGui ships no CMake; build it (core + GLFW/OpenGL3 backends) ourselves.
    add_library(imgui STATIC
      ${imgui_SOURCE_DIR}/imgui.cpp
      ${imgui_SOURCE_DIR}/imgui_draw.cpp
      ${imgui_SOURCE_DIR}/imgui_tables.cpp
      ${imgui_SOURCE_DIR}/imgui_widgets.cpp
      ${imgui_SOURCE_DIR}/imgui_demo.cpp
      ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
      ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
    target_include_directories(imgui PUBLIC
      ${imgui_SOURCE_DIR}
      ${imgui_SOURCE_DIR}/backends)
    target_link_libraries(imgui PUBLIC glfw)

    add_executable(sxwnl_gui ${GUI_SRCS})
    target_include_directories(sxwnl_gui PRIVATE ${stb_SOURCE_DIR})
    target_link_libraries(sxwnl_gui PRIVATE
      sxwnl_core
      imgui
      glad
      glfw
      OpenGL::GL)

    if (MINGW)
      target_link_options(sxwnl_gui PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
  endif()
endif()
