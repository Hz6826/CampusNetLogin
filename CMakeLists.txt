cmake_minimum_required(VERSION 3.21)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# ---------- 构建开关 ----------
option(BUILD_GUI "Build the Qt Widgets GUI application" ON)
if (WIN32)
    set(_default_headless OFF)
else ()
    set(_default_headless ON)
endif ()
option(BUILD_HEADLESS "Build the headless CLI and daemon executable" ${_default_headless})
option(BUILD_TESTS "Build unit tests" OFF)

# ---------- 版本号处理 ----------
# APP_VERSION 可能是 "1.0.0-rc.3" 这种带后缀的形式
# project() 只接受纯数字，所以拆成两部分：
#   PROJECT_VERSION  →  只给 project() 用，比如 "1.0.0"
#   APP_VERSION      →  完整字符串，给 AppInfo 用，比如 "1.0.0-rc.3"

set(APP_VERSION "2.0.0" CACHE STRING "Full project version (may include suffix)")

# 拆出数字部分（遇到非数字字符就切掉）
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" APP_NUMERIC_VERSION "${APP_VERSION}")

# 兜底：万一切出来是空的
if (NOT APP_NUMERIC_VERSION)
    set(APP_NUMERIC_VERSION "0.0.0")
endif ()

project(CampusNetLogin VERSION ${APP_NUMERIC_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ---------- 查找 Qt 模块 ----------
# 6.8 为最低支持版本（与 CI 的 QT_VERSION 对齐），本地更新版本仍可用
find_package(Qt6 6.8 REQUIRED COMPONENTS
        Core
        Network
)

if (BUILD_GUI)
    find_package(Qt6 6.8 REQUIRED COMPONENTS
            Gui
            Widgets
            Svg
    )
endif ()

if (BUILD_HEADLESS)
    if (UNIX AND NOT APPLE)
        find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
    elseif (UNIX)
        find_package(Qt6 6.8 OPTIONAL_COMPONENTS DBus)
    endif ()
endif ()

if (BUILD_TESTS)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    enable_testing()
endif ()

qt_standard_project_setup()

# ---------- 生成 AppInfo.h（含 Git 信息） ----------
set(GIT_VERSION_FILE  ${CMAKE_BINARY_DIR}/generated/git_version.cmake)
set(APPINFO_GENERATED ${CMAKE_BINARY_DIR}/generated/AppInfo.h)

# 每次都跑一次 git 检查，但只有内容变化时才会写文件
add_custom_target(git_version ALL
        COMMAND ${CMAKE_COMMAND}
        -D SRC=${CMAKE_SOURCE_DIR}
        -D OUT=${GIT_VERSION_FILE}
        -P ${CMAKE_SOURCE_DIR}/cmake/GetGitVersion.cmake
        BYPRODUCTS ${GIT_VERSION_FILE}
        COMMENT "Checking git version"
        VERBATIM
)

# AppInfo.h 依赖 git_version.cmake（文件依赖，不是 target 依赖）
# → git_version.cmake 没变时，AppInfo.h 也不会重新生成
add_custom_command(
        OUTPUT ${APPINFO_GENERATED}
        COMMAND ${CMAKE_COMMAND}
        -D SRC=${CMAKE_SOURCE_DIR}
        -D OUT=${APPINFO_GENERATED}
        -D VERSION=${APP_VERSION}
        -D NAME=${PROJECT_NAME}
        -D GIT_VERSION_FILE=${GIT_VERSION_FILE}
        -D BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -P ${CMAKE_SOURCE_DIR}/cmake/GenerateAppInfo.cmake
        DEPENDS
        ${CMAKE_SOURCE_DIR}/src/AppInfo.h.in
        ${CMAKE_SOURCE_DIR}/cmake/GenerateAppInfo.cmake
        ${GIT_VERSION_FILE}
        COMMENT "Generating AppInfo.h"
        VERBATIM
)

add_custom_target(appinfo DEPENDS ${APPINFO_GENERATED})

# ---------- 共享核心静态库（仅依赖 Qt6::Core + Qt6::Network） ----------
add_library(CampusNetLoginCore STATIC
        src/config/Config.cpp
        src/config/Config.h
        src/net/SrunClient.cpp
        src/net/SrunClient.h
        src/net/SrunCrypto.cpp
        src/net/SrunCrypto.h
        src/net/SrunHttpUtils.cpp
        src/net/SrunHttpUtils.h
        src/util/SingleInstance.cpp
        src/util/SingleInstance.h
        src/core/AutoLoginController.cpp
        src/core/AutoLoginController.h
)

add_dependencies(CampusNetLoginCore appinfo)

target_include_directories(CampusNetLoginCore PUBLIC
        src
        ${CMAKE_BINARY_DIR}/generated
)

target_link_libraries(CampusNetLoginCore PUBLIC
        Qt6::Core
        Qt6::Network
)

# ---------- 桌面 GUI 可执行目标 ----------
if (BUILD_GUI)
    qt_add_executable(CampusNetLogin
            src/main.cpp
            src/ui/MainWindow.cpp
            src/ui/MainWindow.h
            src/ui/MainWindowUi.cpp
            src/ui/MainWindowLog.cpp
            src/ui/MainWindowConfig.cpp
            src/ui/MainWindowAuth.cpp
            src/ui/MainWindowInfo.cpp
            src/ui/MainWindowVersion.cpp
            src/ui/MainWindowTheme.cpp
            src/ui/TrayController.cpp
            src/ui/TrayController.h
            src/ui/ThemeUtils.h
            src/platform/AutoStart.cpp
            src/platform/AutoStart.h
            resources/resources.qrc
    )

    set_target_properties(CampusNetLogin PROPERTIES
            WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
    )

    if (APPLE)
        enable_language(OBJCXX)
        find_library(APPKIT_FRAMEWORK AppKit REQUIRED)
        find_library(SERVICE_MANAGEMENT_FRAMEWORK ServiceManagement REQUIRED)
        set_target_properties(CampusNetLogin PROPERTIES
                MACOSX_BUNDLE TRUE
                MACOSX_BUNDLE_BUNDLE_NAME "校园网络助手"
                MACOSX_BUNDLE_GUI_IDENTIFIER com.hz6826.campusnetlogin
                MACOSX_BUNDLE_ICON_FILE AppIcon.icns
                MACOSX_BUNDLE_BUNDLE_VERSION "${APP_NUMERIC_VERSION}"
                MACOSX_BUNDLE_SHORT_VERSION_STRING "${APP_NUMERIC_VERSION}"
        )
        set_source_files_properties(resources/macos/AppIcon.icns
                PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(CampusNetLogin PRIVATE
                resources/macos/AppIcon.icns
                src/platform/MacActivationPolicy.mm
                src/platform/MacAutoStart.mm
        )
        target_link_libraries(CampusNetLogin PRIVATE
                ${APPKIT_FRAMEWORK}
                ${SERVICE_MANAGEMENT_FRAMEWORK}
        )
    endif ()

    if (WIN32)
        # ---------- 生成 Windows 版本资源（VERSIONINFO） ----------
        # FILEVERSION/PRODUCTVERSION 必须是 4 段逗号分隔数字，
        # 所以把 APP_NUMERIC_VERSION（如 "1.0.0"）补齐/截断成 4 段。
        file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")

        string(REPLACE "." ";" _ver_parts "${APP_NUMERIC_VERSION}")
        list(APPEND _ver_parts "0" "0" "0" "0")
        list(GET _ver_parts 0 _ver_major)
        list(GET _ver_parts 1 _ver_minor)
        list(GET _ver_parts 2 _ver_patch)
        list(GET _ver_parts 3 _ver_tweak)
        set(APP_RC_FILEVERSION
                "${_ver_major},${_ver_minor},${_ver_patch},${_ver_tweak}")

        # 配置期生成：版本号变化时 configure_file 会更新，windres 随之重编
        set(VERSION_RC_FILE "${CMAKE_BINARY_DIR}/generated/version.rc")
        configure_file(
                "${CMAKE_SOURCE_DIR}/cmake/Version.rc.in"
                "${VERSION_RC_FILE}"
                @ONLY
        )
        set_source_files_properties("${VERSION_RC_FILE}" PROPERTIES GENERATED TRUE)

        target_sources(CampusNetLogin PRIVATE
                resources/windows/app.rc
                "${VERSION_RC_FILE}"
        )
    endif ()

    target_link_libraries(CampusNetLogin PRIVATE
            CampusNetLoginCore
            Qt6::Gui
            Qt6::Widgets
            Qt6::Svg
            # 自定义标题栏颜色（DWM）
            $<$<PLATFORM_ID:Windows>:dwmapi>
    )

    # ---------- Windows 开发时拷贝 Qt 运行时 DLL ----------
    if (WIN32)
        find_program(WINDEPLOYQT_EXE windeployqt
                HINTS
                "$ENV{QT_ROOT_DIR}/bin"       # install-qt-action
                "${QT_ROOT_DIR}/bin"          # 备用
                "${QT_INSTALL_PATH}/bin"      # 本地路径
        )

        if (WINDEPLOYQT_EXE)
            add_custom_command(TARGET CampusNetLogin POST_BUILD
                    COMMAND "${WINDEPLOYQT_EXE}"
                    --no-translations
                    --no-system-d3d-compiler
                    --no-opengl-sw
                    --compiler-runtime
                    "$<TARGET_FILE:CampusNetLogin>"
                    COMMENT "Running windeployqt to copy Qt runtime")
        else ()
            message(WARNING "windeployqt not found, runtime DLLs may not be copied")
        endif ()
    endif ()
endif ()

# ---------- 无头 CLI / Daemon 可执行目标 ----------
if (BUILD_HEADLESS)
    qt_add_executable(campusnetlogin-cli
            src/cli/main.cpp
            src/cli/CliApp.cpp
            src/cli/CliApp.h
            src/cli/DesktopNotifier.cpp
            src/cli/DesktopNotifier.h
            src/cli/UnixSignalHandler.cpp
            src/cli/UnixSignalHandler.h
    )

    target_link_libraries(campusnetlogin-cli PRIVATE
            CampusNetLoginCore
    )

    if (TARGET Qt6::DBus)
        target_link_libraries(campusnetlogin-cli PRIVATE Qt6::DBus)
        target_compile_definitions(campusnetlogin-cli PRIVATE CAMPUSNET_HAS_DBUS=1)
    endif ()
endif ()

# ---------- 单元测试 ----------
if (BUILD_TESTS)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif ()
endif ()

# ---------- Linux / Unix 安装规则 ----------
if (UNIX AND NOT APPLE)
    include(GNUInstallDirs)

    if (BUILD_HEADLESS)
        install(TARGETS campusnetlogin-cli
                RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
                COMPONENT cli
        )
        install(FILES packaging/systemd/user/campusnetlogin-cli.service
                DESTINATION lib/systemd/user
                COMPONENT cli
        )
        install(FILES packaging/systemd/system/campusnetlogin-cli.service
                DESTINATION lib/systemd/system
                COMPONENT cli
        )
        install(FILES packaging/systemd/sysusers.d/campusnetlogin.conf
                DESTINATION lib/sysusers.d
                COMPONENT cli
        )
        install(FILES packaging/systemd/tmpfiles.d/campusnetlogin.conf
                DESTINATION lib/tmpfiles.d
                COMPONENT cli
        )
        install(FILES LICENSE
                DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/campusnetlogin-cli
                COMPONENT cli
        )
    endif ()

    if (BUILD_GUI)
        install(TARGETS CampusNetLogin
                RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
                COMPONENT gui
        )
        install(CODE
                "file(MAKE_DIRECTORY \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_BINDIR}\")\nexecute_process(COMMAND \"${CMAKE_COMMAND}\" -E create_symlink CampusNetLogin \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_BINDIR}/campusnetlogin\")"
                COMPONENT gui
        )
        install(FILES packaging/arch/campusnetlogin.desktop
                DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
                COMPONENT gui
        )
        foreach (_icon_size 16 32 48 64 128 256)
            install(FILES resources/icons/app/app-${_icon_size}.png
                    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_icon_size}x${_icon_size}/apps
                    RENAME campusnetlogin.png
                    COMPONENT gui
            )
        endforeach ()
        install(DIRECTORY themes/
                DESTINATION ${CMAKE_INSTALL_DATADIR}/Hz6826/CampusNetLogin/themes
                COMPONENT gui
        )
        install(FILES LICENSE
                DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/campusnetlogin
                COMPONENT gui
        )
    endif ()
endif ()
