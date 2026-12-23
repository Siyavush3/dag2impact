cmake_minimum_required(VERSION 3.16)

project(dag2impact
    VERSION 0.1.0
    DESCRIPTION "PR blast radius and schema drift: what a change in DDL, SQL or DAGs breaks downstream"
    HOMEPAGE_URL "https://github.com/Siyavush3/dag2impact"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(DAG2IMPACT_BUILD_TESTS "Build the unit tests" ON)
option(DAG2IMPACT_STATIC_RUNTIME "Link the C/C++ runtime of the command line tool statically" ON)
option(DAG2IMPACT_BUILD_GUI "Build the desktop app (needs Qt 6, or Qt 5.15, with Widgets)" ON)
option(DAG2IMPACT_WIN_RESOURCES "Embed icon and version info on Windows" ON)
option(DAG2IMPACT_DEPLOY_QT "Windows and macOS: copy the Qt libraries into the installed app (windeployqt / macdeployqt)" ON)

if(MSVC)
    if(DAG2IMPACT_STATIC_RUNTIME)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_compile_options(/W4 /utf-8 /permissive- /EHsc /Zc:__cplusplus)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Cores: the dag2drawio analysis and the ddl2dq DDL parser (both vendored, see
# third_party/*/README.md), and dag2impact itself.
# A function, because the Qt app on MSVC needs a second copy built with the DLL runtime.
# ---------------------------------------------------------------------------
function(im_add_cores suffix)
    add_library(d2d_core${suffix} STATIC
        third_party/dag2drawio/app.cpp
        third_party/dag2drawio/graph.cpp
        third_party/dag2drawio/layout.cpp
        third_party/dag2drawio/python.cpp
        third_party/dag2drawio/render.cpp
        third_party/dag2drawio/sql.cpp
        third_party/dag2drawio/util.cpp)
    target_include_directories(d2d_core${suffix} PUBLIC third_party/dag2drawio)
    target_compile_definitions(d2d_core${suffix} PRIVATE DAG2DRAWIO_VERSION="1.0.0")

    add_library(ddl_core${suffix} STATIC
        third_party/ddl2dq/data.cpp
        third_party/ddl2dq/ddl.cpp
        third_party/ddl2dq/pipeline.cpp)
    target_include_directories(ddl_core${suffix} PUBLIC third_party/ddl2dq)
    target_link_libraries(ddl_core${suffix} PUBLIC d2d_core${suffix})

    add_library(im_core${suffix} STATIC
        src/core/columns.cpp
        src/core/diff.cpp
        src/core/history.cpp
        src/core/drawio.cpp
        src/core/impact.cpp
        src/core/path.cpp
        src/core/report.cpp
        src/core/runner.cpp
        src/core/schema.cpp
        src/core/snapshot.cpp
        src/core/textutil.cpp)
    target_include_directories(im_core${suffix} PUBLIC src/core)
    target_link_libraries(im_core${suffix} PUBLIC ddl_core${suffix})
    target_compile_definitions(im_core${suffix} PRIVATE DAG2IMPACT_VERSION="${PROJECT_VERSION}")
endfunction()
im_add_cores("")

if(WIN32 AND DAG2IMPACT_WIN_RESOURCES)
    configure_file(resources/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)
endif()

function(im_static_runtime target)
    if(DAG2IMPACT_STATIC_RUNTIME AND NOT MSVC)
        if(MINGW)
            target_link_options(${target} PRIVATE -static)
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
        endif()
    endif()
endfunction()

add_executable(dag2impact src/cli/main.cpp)
target_link_libraries(dag2impact PRIVATE im_core)
im_static_runtime(dag2impact)
if(WIN32)
    target_link_libraries(dag2impact PRIVATE shell32)
    if(DAG2IMPACT_WIN_RESOURCES)
        target_sources(dag2impact PRIVATE resources/cli.rc)
        target_include_directories(dag2impact PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated resources)
    endif()
endif()

# ---------------------------------------------------------------------------
# Desktop app (Qt Widgets)
# ---------------------------------------------------------------------------
if(DAG2IMPACT_BUILD_GUI)
    find_package(QT NAMES Qt6 Qt5 COMPONENTS Widgets QUIET)
    if(QT_VERSION_MAJOR)
        find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
        if(QT_VERSION_MAJOR EQUAL 5 AND Qt5Widgets_VERSION VERSION_LESS 5.15)
            message(FATAL_ERROR "The desktop app needs Qt 5.15 or Qt 6 (found ${Qt5Widgets_VERSION})")
        endif()
        message(STATUS "Desktop app: Qt ${QT_VERSION_MAJOR} (${QT_DIR})")
        # Qt 6.8 and older link the AGL framework on macOS, but the macOS 26 SDK
        # no longer has it and the app does not need it: drop it from the link.
        if(APPLE AND TARGET WrapOpenGL::WrapOpenGL)
            get_target_property(IM_GL_LIBS WrapOpenGL::WrapOpenGL INTERFACE_LINK_LIBRARIES)
            if(IM_GL_LIBS)
                list(FILTER IM_GL_LIBS EXCLUDE REGEX "(^|[/ ])AGL(\\.framework)?$")
                set_target_properties(WrapOpenGL::WrapOpenGL PROPERTIES INTERFACE_LINK_LIBRARIES "${IM_GL_LIBS}")
            endif()
        endif()
    else()
        message(WARNING "Qt Widgets was not found: only the command line tool is built. "
                        "Install Qt 6 (or 5.15) or pass -DDAG2IMPACT_BUILD_GUI=OFF.")
    endif()
endif()

if(DAG2IMPACT_BUILD_GUI AND QT_VERSION_MAJOR)
    # Qt is built with the DLL runtime of MSVC, so the app and its copy of the cores use it too.
    if(MSVC AND DAG2IMPACT_STATIC_RUNTIME)
        im_add_cores("_gui")
        foreach(t d2d_core_gui ddl_core_gui im_core_gui)
            set_property(TARGET ${t} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
        endforeach()
        set(IM_GUI_CORE im_core_gui)
    else()
        set(IM_GUI_CORE im_core)
    endif()
    add_executable(dag2impact-gui WIN32 MACOSX_BUNDLE
        src/gui/main.cpp
        src/gui/mainwindow.cpp
        src/gui/diagramview.cpp
        src/gui/pathview.cpp
        src/gui/theme.cpp
        src/gui/i18n.cpp
        resources/gui.qrc)
    set_target_properties(dag2impact-gui PROPERTIES
        AUTORCC ON
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
        MACOSX_BUNDLE_BUNDLE_NAME "dag2impact"
        MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.siyavush3.dag2impact"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    if(APPLE)
        set_target_properties(dag2impact-gui PROPERTIES OUTPUT_NAME "dag2impact")
    endif()
    target_link_libraries(dag2impact-gui PRIVATE ${IM_GUI_CORE} Qt::Widgets)
    if(MSVC AND QT_VERSION_MAJOR EQUAL 5)
        # Newer MSVC removed stdext functions that the Qt 5.15 headers use.
        target_compile_options(dag2impact-gui PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/gui/qt5_msvc_compat.h")
    endif()
    target_include_directories(dag2impact-gui PRIVATE src/gui)
    if(WIN32 AND DAG2IMPACT_WIN_RESOURCES)
        target_sources(dag2impact-gui PRIVATE resources/gui.rc)
        target_include_directories(dag2impact-gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated resources)
    endif()
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
if(WIN32)
    set(IM_DOC_DIR .)
else()
    set(IM_DOC_DIR share/doc/dag2impact)
endif()
install(TARGETS dag2impact RUNTIME DESTINATION bin)
if(TARGET dag2impact-gui)
    install(TARGETS dag2impact-gui RUNTIME DESTINATION bin BUNDLE DESTINATION .)
    if(WIN32 AND DAG2IMPACT_DEPLOY_QT)
        # Copy the Qt libraries and plugins next to the app.
        get_target_property(IM_QMAKE Qt${QT_VERSION_MAJOR}::qmake IMPORTED_LOCATION)
        get_filename_component(IM_QT_BIN "${IM_QMAKE}" DIRECTORY)
        find_program(IM_WINDEPLOYQT windeployqt HINTS "${IM_QT_BIN}" NO_DEFAULT_PATH)
        if(IM_WINDEPLOYQT)
            set(IM_DEPLOY_ARGS --no-translations --no-system-d3d-compiler --no-opengl-sw --no-network)
            if(QT_VERSION_MAJOR EQUAL 6 AND Qt6_VERSION VERSION_GREATER_EQUAL 6.5)
                list(APPEND IM_DEPLOY_ARGS --skip-plugin-types generic,networkinformation,tls)
            endif()
            if(MSVC)
                # The Visual C++ runtime is copied by InstallRequiredSystemLibraries below.
                list(APPEND IM_DEPLOY_ARGS --no-compiler-runtime)
            endif()
            install(CODE "set(IM_WINDEPLOYQT \"${IM_WINDEPLOYQT}\")")
            install(CODE "set(IM_DEPLOY_ARGS \"${IM_DEPLOY_ARGS}\")")
            install(CODE "set(IM_APP_NAME \"$<TARGET_FILE_NAME:dag2impact-gui>\")")
            install(CODE [[
                set(_app "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/${IM_APP_NAME}")
                message(STATUS "windeployqt: ${_app}")
                execute_process(COMMAND "${IM_WINDEPLOYQT}" ${IM_DEPLOY_ARGS} "${_app}"
                                RESULT_VARIABLE _rc OUTPUT_QUIET)
                if(NOT _rc EQUAL 0)
                    message(FATAL_ERROR "windeployqt failed: ${_rc}")
                endif()
            ]])
        else()
            message(WARNING "windeployqt was not found: install will not contain the Qt libraries")
        endif()
        if(MSVC)
            set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin)
            set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
            include(InstallRequiredSystemLibraries)
        endif()
    endif()
    if(APPLE AND DAG2IMPACT_DEPLOY_QT)
        get_target_property(IM_QMAKE Qt${QT_VERSION_MAJOR}::qmake IMPORTED_LOCATION)
        get_filename_component(IM_QT_BIN "${IM_QMAKE}" DIRECTORY)
        find_program(IM_MACDEPLOYQT macdeployqt HINTS "${IM_QT_BIN}" NO_DEFAULT_PATH)
        if(IM_MACDEPLOYQT)
            install(CODE "set(IM_MACDEPLOYQT \"${IM_MACDEPLOYQT}\")")
            install(CODE [[
                set(_app "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/dag2impact.app")
                message(STATUS "macdeployqt: ${_app}")
                execute_process(COMMAND "${IM_MACDEPLOYQT}" "${_app}" RESULT_VARIABLE _rc)
                if(NOT _rc EQUAL 0)
                    message(FATAL_ERROR "macdeployqt failed: ${_rc}")
                endif()
            ]])
        endif()
    endif()
    if(UNIX AND NOT APPLE)
        install(FILES resources/dag2impact.desktop DESTINATION share/applications)
        install(FILES resources/app.png DESTINATION share/icons/hicolor/256x256/apps RENAME dag2impact.png)
    endif()
endif()
install(FILES README.md README.ru.md LICENSE CHANGELOG.md DESTINATION ${IM_DOC_DIR})
install(DIRECTORY examples DESTINATION ${IM_DOC_DIR})

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(DAG2IMPACT_BUILD_TESTS)
    enable_testing()
    add_executable(dag2impact_tests tests/test_main.cpp)
    target_link_libraries(dag2impact_tests PRIVATE im_core)
    target_compile_definitions(dag2impact_tests PRIVATE DAG2IMPACT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME unit COMMAND dag2impact_tests)
    add_test(NAME help COMMAND dag2impact --help)
    add_test(NAME examples_folders
             COMMAND dag2impact --base ${CMAKE_CURRENT_SOURCE_DIR}/examples/base
                     --head ${CMAKE_CURRENT_SOURCE_DIR}/examples/head -o ${CMAKE_CURRENT_BINARY_DIR}/out_impact -q)
    add_test(NAME examples_md_stdout
             COMMAND dag2impact --base ${CMAKE_CURRENT_SOURCE_DIR}/examples/base
                     --head ${CMAKE_CURRENT_SOURCE_DIR}/examples/head -f md -o - --lang ru -q)
    # The examples break contracts on purpose: --fail-on breaking must give exit code 3.
    add_test(NAME examples_fail_on
             COMMAND dag2impact --base ${CMAKE_CURRENT_SOURCE_DIR}/examples/base
                     --head ${CMAKE_CURRENT_SOURCE_DIR}/examples/head -f json -o - --fail-on breaking -q)
    set_tests_properties(examples_fail_on PROPERTIES WILL_FAIL ON)
    if(TARGET dag2impact-gui)
        # Runs the app on the examples without showing a window and checks every view.
        add_test(NAME gui_selftest
                 COMMAND dag2impact-gui --self-test ${CMAKE_CURRENT_BINARY_DIR}/out_gui
                         --base ${CMAKE_CURRENT_SOURCE_DIR}/examples/base
                         --head ${CMAKE_CURRENT_SOURCE_DIR}/examples/head)
        set_tests_properties(gui_selftest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()

# ---------------------------------------------------------------------------
# Packages (cpack): zip / tar.gz / deb
# ---------------------------------------------------------------------------
set(CPACK_PACKAGE_NAME "dag2impact")
set(CPACK_PACKAGE_VENDOR "dag2impact contributors")
set(CPACK_PACKAGE_CONTACT "dag2impact contributors <noreply@github.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_STRIP_FILES ON)
set(CPACK_DEBIAN_PACKAGE_SECTION "devel")
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "Blast radius of a pull request for data pipelines.
 Compares two states of a repository (DDL, SQL and Airflow DAGs) and shows
 which changes break contracts, which tables and DAGs are downstream, and
 whether CI should block the merge. Markdown, JSON, HTML and draw.io output.
 Includes a command line tool and a desktop app.")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
elseif(APPLE)
    set(CPACK_GENERATOR "TGZ")
else()
    set(CPACK_GENERATOR "TGZ;DEB")
endif()
include(CPack)
