# FFSM app build (Dear ImGui UI) for the Switch (deko3d, devkitPro) and the PC preview (GLFW + OpenGL 3, Linux/WSLg).
# Use the scripts, which run the right Docker image:  scripts/ui-build.sh pc|switch [version] [title]
#   PC:     cmake -S . -B build-ui-pc -G Ninja
#   Switch: cmake -S . -B build-ui-switch -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake
# Sources: everything in framework/ (shared, identical in every project) + game/src and game/ui (this game). The project's
# identity (names, title id, app id) comes from project.conf. Optional per-game additions: game/game.cmake.
cmake_minimum_required(VERSION 3.13)
project(ffsm_app C CXX)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR})

# ---- project.conf: KEY="value" lines -> CMake variables CONF_<KEY>
file(STRINGS ${ROOT}/project.conf CONF_LINES REGEX "^[A-Z_]+=\"[^\"]*\"")
foreach (line IN LISTS CONF_LINES)
    string(REGEX REPLACE "^([A-Z_]+)=\"([^\"]*)\".*" "\\1" key "${line}")
    string(REGEX REPLACE "^([A-Z_]+)=\"([^\"]*)\".*" "\\2" val "${line}")
    set(CONF_${key} "${val}")
endforeach ()
set(REQUIRED_KEYS APP_ID APP_NAME GAME_NAME TITLE_ID CODE_REPO)
if ("${CONF_KIND}" STREQUAL "hub")  # a hub has no game: GAME_NAME and TITLE_ID get placeholders in the generated header
    set(REQUIRED_KEYS APP_ID APP_NAME CODE_REPO)
endif ()
foreach (k IN LISTS REQUIRED_KEYS)
    if (NOT CONF_${k})
        message(FATAL_ERROR "project.conf: ${k} missing")
    endif ()
endforeach ()
set(GEN ${CMAKE_BINARY_DIR}/gen)
execute_process(COMMAND sh ${ROOT}/tools/project-conf-header.sh ${ROOT}/project.conf ${GEN}/ffsm_project_conf.h RESULT_VARIABLE rc)
if (NOT rc EQUAL 0)
    message(FATAL_ERROR "tools/project-conf-header.sh failed")
endif ()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ROOT}/project.conf)

set(APP_TITLE "${CONF_APP_NAME}" CACHE STRING "Title in the homebrew menu (dev builds add \"(dev)\")")
set(APP_VERSION "0.0.0-local" CACHE STRING "Version shown in the app and the NACP")
set(TARGET ${CONF_APP_ID})
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif ()

set(IMGUI_DIR ${ROOT}/third_party/imgui)
file(GLOB CORE_SRC ${ROOT}/framework/core/src/*.cpp ${ROOT}/game/src/*.cpp)
file(GLOB UI_SRC ${ROOT}/framework/ui/screen_*.cpp ${ROOT}/game/ui/*.cpp)
set(APP_SRC
    ${ROOT}/framework/ui/app.cpp ${ROOT}/framework/ui/widgets.cpp ${UI_SRC}
    ${ROOT}/framework/app/model.cpp ${ROOT}/framework/app/config_file.cpp ${ROOT}/framework/app/diag_upload.cpp
    ${ROOT}/framework/app/http_curl.cpp ${ROOT}/framework/app/logic/ui_logic.cpp
    ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp)
set(APP_INCLUDE ${ROOT}/framework/ui ${ROOT}/framework/app ${ROOT}/framework/core/include ${ROOT}/game/include ${ROOT}/game/generated
    ${GEN} ${IMGUI_DIR})

if (NINTENDO_SWITCH)
    set(NX_DIR ${ROOT}/third_party/imgui_nx)
    add_executable(${TARGET} ${APP_SRC} ${CORE_SRC} ${ROOT}/framework/ui/main_switch.cpp ${NX_DIR}/imgui_deko3d.cpp ${NX_DIR}/imgui_nx.cpp
                   ${ROOT}/framework/app/savefs.cpp ${ROOT}/framework/app/platform_switch.cpp)
    target_include_directories(${TARGET} PRIVATE ${APP_INCLUDE} ${NX_DIR} ${DEVKITPRO}/portlibs/switch/include)
    target_link_libraries(${TARGET} PRIVATE curl mbedtls mbedx509 mbedcrypto z deko3d)
    set_target_properties(${TARGET} PROPERTIES SUFFIX ".elf")

    # romfs: the two shaders (compiled with uam) and the CA bundle for libcurl
    set(ROMFS ${CMAKE_BINARY_DIR}/romfs)
    add_custom_command(OUTPUT ${ROMFS}/shaders/imgui_vsh.dksh ${ROMFS}/shaders/imgui_fsh.dksh ${ROMFS}/cacert.pem
        COMMAND ${CMAKE_COMMAND} -E make_directory ${ROMFS}/shaders
        COMMAND ${NX_UAM_EXE} -s vert -o ${ROMFS}/shaders/imgui_vsh.dksh ${NX_DIR}/imgui_vsh.glsl
        COMMAND ${NX_UAM_EXE} -s frag -o ${ROMFS}/shaders/imgui_fsh.dksh ${NX_DIR}/imgui_fsh.glsl
        COMMAND ${CMAKE_COMMAND} -E copy ${ROOT}/framework/resources/cacert.pem ${ROMFS}/cacert.pem
        DEPENDS ${NX_DIR}/imgui_vsh.glsl ${NX_DIR}/imgui_fsh.glsl ${ROOT}/framework/resources/cacert.pem VERBATIM)
    add_custom_target(${TARGET}.nro ALL DEPENDS ${TARGET} ${ROMFS}/shaders/imgui_vsh.dksh ${ROMFS}/shaders/imgui_fsh.dksh ${ROMFS}/cacert.pem
        COMMAND ${NX_NACPTOOL_EXE} --create "${APP_TITLE}" "yurigm1" "${APP_VERSION}" ${TARGET}.nacp
        COMMAND ${NX_ELF2NRO_EXE} ${TARGET}.elf ${TARGET}.nro --icon=${ROOT}/game/assets/icon.jpg --nacp=${TARGET}.nacp --romfsdir=${ROMFS}
        VERBATIM)
else ()
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
    add_subdirectory(${ROOT}/third_party/glfw ${CMAKE_BINARY_DIR}/glfw EXCLUDE_FROM_ALL)
    find_package(OpenGL REQUIRED)
    find_package(CURL REQUIRED)
    find_package(Threads REQUIRED)
    add_executable(${TARGET} ${APP_SRC} ${CORE_SRC} ${ROOT}/framework/ui/main_pc.cpp ${ROOT}/framework/app/platform_pc.cpp
                   ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
    target_include_directories(${TARGET} PRIVATE ${APP_INCLUDE} ${ROOT}/third_party/stb ${CURL_INCLUDE_DIRS})
    target_link_libraries(${TARGET} PRIVATE glfw OpenGL::GL ${CURL_LIBRARIES} Threads::Threads ${CMAKE_DL_LIBS})
    # PC preview font: DejaVu Sans (free license) from the Docker image; the Switch uses the console's shared font
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf ${CMAKE_BINARY_DIR}/resources/font/ui_font.ttf)
endif ()

target_compile_definitions(${TARGET} PRIVATE APP_VERSION="${APP_VERSION}" IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
target_compile_options(${TARGET} PRIVATE -ffunction-sections -fdata-sections)

# Optional game additions (extra libraries, generated sources...). Not synced: game/ belongs to the project.
if (EXISTS ${ROOT}/game/game.cmake)
    include(${ROOT}/game/game.cmake)
endif ()
