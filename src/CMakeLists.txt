cmake_minimum_required(VERSION 3.24)

if(WIN32)
    project(RdpBox VERSION 2.6.8 LANGUAGES CXX RC)
else()
    project(RdpBox VERSION 2.6.8 LANGUAGES CXX)
    find_package(OpenSSL REQUIRED)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)

option(BUILD_TEST "Build test targets." OFF)
option(RDPBOX_BUILD_LEGACY "Build the legacy MFC UI target." OFF)
option(RDPBOX_BUILD_QT "Build the Qt UI target." OFF)

if(WIN32)
    if(BUILD_TEST OR RDPBOX_BUILD_LEGACY)
        set(CMAKE_MFC_FLAG 2)
    endif()

    find_package(FreeRDP CONFIG REQUIRED)
    find_package(FreeRDP-Client CONFIG REQUIRED)
    find_package(WinPR CONFIG REQUIRED)
    find_package(OpenSSL REQUIRED)

    get_target_property(FREERDP_INCLUDE_DIRS freerdp INTERFACE_INCLUDE_DIRECTORIES)
else()
    # MFC legacy UI and the Windows-only tests are not built off Windows.
    set(BUILD_TEST OFF CACHE BOOL "" FORCE)
    set(RDPBOX_BUILD_LEGACY OFF CACHE BOOL "" FORCE)

    find_package(OpenSSL REQUIRED)
    find_package(Threads REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FREERDP3 REQUIRED IMPORTED_TARGET freerdp3 freerdp-client3 winpr3)
    # Debian's libcjson-dev ships pkg-config only, no CMake config.
    pkg_check_modules(CJSON REQUIRED IMPORTED_TARGET libcjson)
endif()

find_package(nlohmann_json CONFIG REQUIRED)
if(WIN32)
    find_package(cJSON CONFIG REQUIRED)
endif()

set(RDPBOX_VERSION_OVERRIDE "" CACHE STRING "Override the RdpBox display/update version.")

set(RDPBOX_DISPLAY_VERSION "${PROJECT_VERSION}")
find_package(Git QUIET)
if(GIT_FOUND AND RDPBOX_VERSION_OVERRIDE STREQUAL "")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --tags --exact-match HEAD
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        RESULT_VARIABLE RDPBOX_GIT_TAG_RESULT
        OUTPUT_VARIABLE RDPBOX_GIT_TAG
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(RDPBOX_GIT_TAG_RESULT EQUAL 0 AND NOT RDPBOX_GIT_TAG STREQUAL "")
        set(RDPBOX_DISPLAY_VERSION "${RDPBOX_GIT_TAG}")
    endif()

endif()

if(NOT RDPBOX_VERSION_OVERRIDE STREQUAL "")
    set(RDPBOX_DISPLAY_VERSION "${RDPBOX_VERSION_OVERRIDE}")
endif()

set(RDPBOX_GITHUB_URL_VALUE "https://github.com/o3ku/RdpBox")

if(MSVC)
    # Embed resources/app.manifest (PerMonitorV2 DPI awareness + Common
    # Controls v6) into both Windows executables. /MANIFESTINPUT merges it
    # into the linker-generated manifest instead of replacing it, so the
    # MFC #pragma manifestdependency and any Qt static-lib dependency keep
    # working; no .rc carries an RT_MANIFEST resource, so there is no
    # duplicate-resource conflict with app_icon.rc / qt_resources.qrc.
    # (Adding the .manifest as a source only embeds under the VS
    # generator; the presets/CI use Ninja.) LINK_DEPENDS makes a manifest
    # edit relink, which the link option alone would not.
    function(rdpbox_embed_app_manifest target)
        # The .manifest must be a target source: with Ninja, CMake builds
        # the mt.exe merge rule from manifest sources, and a bare
        # /MANIFESTINPUT link option is not parsed into that rule
        # (mt fails with "No manifest inputs were specified").
        target_sources(${target} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.manifest"
        )
        target_link_options(${target} PRIVATE "/MANIFEST:EMBED")
    endfunction()
endif()

# Framework-free sources shared by both UI frontends. Listed exactly once:
# a file belongs here only if it compiles without Qt and without MFC, on
# every platform the Qt build targets.
set(RDPBOX_COMMON_SOURCES
    common/rdp/RdpSessionKeyboardHook.h
    common/rdp/RdpSessionKeyboardHook.cpp
    common/ui/MainWindowShortcuts.h
    common/ui/MainWindowShortcuts.cpp
    common/AppPaths.h
    common/AppPaths.cpp
    common/ConnectionLaunchArgs.h
    common/ConnectionLaunchArgs.cpp
    common/PasswordProtection.h
    common/PasswordProtection.cpp
    common/PasswordProtectionStartup.h
    common/PasswordProtectionStartup.cpp
    common/UpdateClient.h
    common/UpdateClient.cpp
    common/profiles/AddressLineEdit.h
    common/profiles/AddressLineEdit.cpp
    common/profiles/Profile.h
    common/profiles/ProfileRepository.h
    common/profiles/ProfileRepository.cpp
    common/rdp/FrameBufferMemory.h
    common/rdp/FrameRetentionPolicy.h
    common/rdp/RdpFrameDelivery.h
    common/rdp/RdpFrameDirtyCopy.h
    common/rdp/RdpFrameDirtyCopy.cpp
    common/rdp/RdpFrameWakeup.h
    common/rdp/RdpWorkerWakeup.h
    common/rdp/FreeRdpProcess.h
    common/rdp/FreeRdpProcess.cpp
    common/rdp/FreeRdpProcessNative.h
    common/rdp/FreeRdpProcessNative.cpp
    common/rdp/ClipboardImage.h
    common/rdp/ClipboardImage.cpp
    common/rdp/PlatformClipboardBackend.h
    common/rdp/RdpClipboardBridge.h
    common/rdp/RdpClipboardBridge.cpp
    common/rdp/RdpCursorClassifier.h
    common/rdp/RdpDisplayScale.h
    common/rdp/RdpCursorClassifier.cpp
    common/rdp/RdpPointerAlpha.h
    common/rdp/RdpPointerAlpha.cpp
    common/rdp/RdpInputEventUtil.h
    common/rdp/RdpInputModifiers.h
    common/rdp/RdpInputModifiers.cpp
    common/rdp/RdpKeyboardHookState.h
    common/rdp/RdpKeyboardInputRouter.h
    common/rdp/RdpKeyboardInputRouter.cpp
    common/rdp/RdpKeyboardPhysicalState.h
    common/rdp/RdpKeyboardPhysicalProbing.h
    common/rdp/RdpKeyboardPhysicalProbing.cpp
    common/rdp/RdpMouseMoveCoalescer.h
    common/rdp/RdpMouseMoveCoalescer.cpp
    common/rdp/RdpRemoteCursorState.h
    common/rdp/RdpRemoteCursorState.cpp
    common/rdp/RdpModifierSyncTracker.h
    common/rdp/RdpModifierSyncTracker.cpp
    common/rdp/RdpReconnectInteraction.h
    common/rdp/RdpConnectSequence.h
    common/rdp/RdpConnectSequence.cpp
    common/rdp/RdpErrorText.h
    common/rdp/RdpReservedShortcutTracker.h
    common/rdp/RdpReservedShortcutTracker.cpp
    common/rdp/RdpSessionKeyboardState.h
    common/rdp/RdpSessionKeyboardState.cpp
    common/rdp/RdpSessionMouseState.h
    common/rdp/RdpSessionMouseState.cpp
    common/rdp/RdpResizeBurstTracker.h
    common/rdp/RdpResizeBurstTracker.cpp
    common/rdp/RdpResolutionRecovery.h
    common/rdp/RdpResolutionRecovery.cpp
    common/rdp/RdpSessionViewBehavior.h
    common/rdp/RdpSessionViewBehavior.cpp
    common/rdp/WindowsClipboardBackend.h
    common/rdp/WindowsClipboardBehavior.h
    common/ui/ConnectionListBehavior.h
    common/ui/ConnectionListBehavior.cpp
    common/ui/ConnectionsTableGeometry.h
    common/ui/ConnectionsTableGeometry.cpp
    common/ui/ProfileEditBehavior.h
    common/ui/ProfileEditBehavior.cpp
    common/ui/MainWindowTabBehavior.h
    common/ui/MainWindowTabBehavior.cpp
    common/ui/MainWindowSessionBehavior.h
    common/ui/MainWindowSessionBehavior.cpp
    common/ui/MainWindowUpdateBehavior.h
    common/ui/MainWindowUpdateBehavior.cpp
    common/ui/WindowStateScaling.h
    common/ui/WindowStateScaling.cpp
)

# Windows-only shared sources (clipboard backend, Win32 input helpers).
# Both UIs get them on Windows; the Qt Linux build never sees them, so the
# old per-file REMOVE_ITEM hack is gone.
set(RDPBOX_COMMON_WIN32_SOURCES
    common/rdp/ClipboardWindowReady.h
    common/rdp/RdpInputEventUtil.cpp
    common/rdp/WindowsClipboardBackend.cpp
    common/rdp/WindowsClipboardBackendDataObject.cpp
    common/rdp/WindowsClipboardBackendWindow.cpp
    common/rdp/WindowsClipboardBackendFiles.cpp
    common/rdp/WindowsClipboardBackendFormats.cpp
    common/rdp/WindowsClipboardBackendInternal.h
    common/rdp/WindowsClipboardBehavior.cpp
    resources/resource.h
    resources/app_icon.rc
)

set(RDPBOX_QT_SOURCES
    ${RDPBOX_COMMON_SOURCES}
    qtui/FramelessWin.h
    qtui/QtMain.cpp
    qtui/QtCaptionIcons.h
    qtui/QtCaptionIcons.cpp
    qtui/QtMainWindow.h
    qtui/QtMainWindow.cpp
    qtui/QtRdpSessionWidget.h
    qtui/QtRdpSessionWidget.cpp
    qtui/QtWindowChromeBehavior.h
    qtui/QtWindowChromeBehavior.cpp
    qtui/QtProfileDialog.h
    qtui/QtProfileDialog.cpp
    qtui/QtRdpKeyboardInput.h
    qtui/QtShortcutSettings.h
    qtui/QtShortcutSettings.cpp
    resources/qt_resources.qrc
)

if(WIN32)
    list(APPEND RDPBOX_QT_SOURCES
        ${RDPBOX_COMMON_WIN32_SOURCES}
    )
endif()

set(RDPBOX_SOURCES
    ${RDPBOX_COMMON_SOURCES}
    ${RDPBOX_COMMON_WIN32_SOURCES}
    common/NativeTypes.h
    common/Win32String.h
    common/session/SessionResumePolicy.h
    mfcui/RdpBoxApp.h
    mfcui/RdpBoxApp.cpp
    mfcui/WinMain.cpp
    mfcui/MainWindow.h
    mfcui/MainWindow.cpp
    mfcui/MainWindowChrome.cpp
    mfcui/MainWindowSessions.cpp
    mfcui/MainWindowUpdate.cpp
    mfcui/session/RdpFocusNotification.h
    mfcui/session/RdpFocusNotification.cpp
    mfcui/session/RdpProcessEventBehavior.h
    mfcui/session/RdpProcessEventBehavior.cpp
    mfcui/session/RdpProcessEventQueueBehavior.h
    mfcui/session/RdpProcessEventQueueBehavior.cpp
    mfcui/session/RdpResumeRecovery.h
    mfcui/session/RdpResumeRecovery.cpp
    mfcui/session/RdpSessionView.h
    mfcui/session/RdpSessionView.cpp
    mfcui/session/RdpSessionViewInput.cpp
    mfcui/session/RdpSessionViewMessages.cpp
    mfcui/session/RdpSessionViewRendering.cpp
    mfcui/session/SessionManager.h
    mfcui/session/SessionManagerInterfaces.h
    mfcui/session/SessionManager.cpp
    mfcui/session/SessionManagerMfc.cpp
    mfcui/session/SessionCollectionBehavior.h
    mfcui/session/SessionCollectionBehavior.cpp
    mfcui/session/SessionTabBehavior.h
    mfcui/session/SessionTabBehavior.cpp
    mfcui/AboutDialog.h
    mfcui/AboutDialog.cpp
    mfcui/ShortcutsDialog.h
    mfcui/ShortcutsDialog.cpp
    mfcui/BrowserTabBehavior.h
    mfcui/BrowserTabBehavior.cpp
    mfcui/ProfileEditDialog.h
    mfcui/ProfileEditDialog.cpp
    mfcui/ConnectionListDialog.h
    mfcui/ConnectionListDialog.cpp
    mfcui/ConnectionsTableCtrl.h
    mfcui/ConnectionsTableCtrl.cpp
    mfcui/BrowserTabBar.h
    mfcui/BrowserTabBar.cpp
    mfcui/MainWindowLayoutBehavior.h
    mfcui/MainWindowLayoutBehavior.cpp
    mfcui/FlatButton.h
    mfcui/FlatButton.cpp
    mfcui/FlatMessageDialog.h
    mfcui/FlatMessageDialog.cpp
    mfcui/PasswordEyeButton.h
    mfcui/PasswordEyeButton.cpp
    mfcui/SearchEdit.h
    mfcui/SearchEdit.cpp
    mfcui/SessionHostWnd.h
    mfcui/SessionHostWnd.cpp
    mfcui/ParentResizeForwarder.h
    mfcui/ParentResizeForwarder.cpp
    mfcui/DialogStyle.h
    mfcui/Win10Theme.h
    mfcui/WindowFrameMetrics.h
    mfcui/WindowFrameMetrics.cpp
    resources/mfc_ui.rc
)

if(RDPBOX_BUILD_QT)
    find_package(Qt5 5.15 CONFIG REQUIRED COMPONENTS Widgets Svg)

    if(WIN32)
        add_executable(RdpBox WIN32 ${RDPBOX_QT_SOURCES})
    else()
        add_executable(RdpBox ${RDPBOX_QT_SOURCES})
    endif()

    set_target_properties(RdpBox PROPERTIES
        AUTOMOC ON
        AUTORCC ON
        OUTPUT_NAME "RdpBoxQt"
    )

    if(MSVC)
        rdpbox_embed_app_manifest(RdpBox)
    endif()

    target_compile_definitions(RdpBox PRIVATE
        RDPBOX_VERSION=L"${RDPBOX_DISPLAY_VERSION}"
        RDPBOX_GITHUB_URL=L"${RDPBOX_GITHUB_URL_VALUE}"
    )

    if(WIN32)
        target_compile_definitions(RdpBox PRIVATE
            UNICODE
            _UNICODE
            _CRT_SECURE_NO_WARNINGS
            WINVER=0x0A00
            _WIN32_WINNT=0x0A00
            NOMINMAX
            WIN32_LEAN_AND_MEAN
        )
    endif()

    target_include_directories(RdpBox PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # Ship pre-built UI translations next to the executable
    # (runtime loads <appdir>/translations/rdpbox_*.qm).
    add_custom_command(TARGET RdpBox POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RdpBox>/translations"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/qtui/translations/rdpbox_zh.qm"
            "${CMAKE_CURRENT_SOURCE_DIR}/qtui/translations/qtbase_zh_CN.qm"
            "$<TARGET_FILE_DIR:RdpBox>/translations/"
    )

    foreach(_freerdp_include_dir IN LISTS FREERDP_INCLUDE_DIRS)
        if(EXISTS "${_freerdp_include_dir}/freerdp3")
            target_include_directories(RdpBox PRIVATE "${_freerdp_include_dir}/freerdp3")
        endif()
    endforeach()

    if(WIN32)
        target_link_libraries(RdpBox PRIVATE
            Qt5::Widgets
            Qt5::Svg
            freerdp
            freerdp-client
            winpr
            nlohmann_json::nlohmann_json
            cjson

            Bcrypt
            Ws2_32
            Crypt32
            Imm32
            Ole32
            Shell32
            User32
            Gdi32
            OpenSSL::Crypto
        )

        if(TARGET Qt5::WinMain)
            target_link_libraries(RdpBox PRIVATE Qt5::WinMain)
        endif()
    else()
        target_link_libraries(RdpBox PRIVATE
            Qt5::Widgets
            Qt5::Svg
            PkgConfig::FREERDP3
            PkgConfig::CJSON
            OpenSSL::Crypto
            nlohmann_json::nlohmann_json
            Threads::Threads
        )
    endif()
endif()

if(RDPBOX_BUILD_LEGACY)
    add_executable(RdpBoxLegacy WIN32 ${RDPBOX_SOURCES})

    target_compile_definitions(RdpBoxLegacy PRIVATE
        _AFXDLL
        UNICODE
        _UNICODE
        _CRT_SECURE_NO_WARNINGS
        RDPBOX_VERSION=L"${RDPBOX_DISPLAY_VERSION}"
        RDPBOX_GITHUB_URL=L"${RDPBOX_GITHUB_URL_VALUE}"
        WINVER=0x0A00
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )

    target_include_directories(RdpBoxLegacy PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    foreach(_freerdp_include_dir IN LISTS FREERDP_INCLUDE_DIRS)
        if(EXISTS "${_freerdp_include_dir}/freerdp3")
            target_include_directories(RdpBoxLegacy PRIVATE "${_freerdp_include_dir}/freerdp3")
        endif()
    endforeach()

    target_link_libraries(RdpBoxLegacy PRIVATE
        freerdp
        freerdp-client
        winpr
        nlohmann_json::nlohmann_json

        Bcrypt
        Crypt32
        Imm32
        Ole32
        Shell32
        Comctl32
        Dwmapi
        Msimg32
        UxTheme
        Gdiplus
            Ws2_32
            OpenSSL::Crypto
    )

    if(MSVC)
        set_target_properties(RdpBoxLegacy PROPERTIES
            OUTPUT_NAME "RdpBox"
            LINK_FLAGS "/ENTRY:WinMainCRTStartup"
        )
        rdpbox_embed_app_manifest(RdpBoxLegacy)
    endif()
endif()

if(BUILD_TEST)
    include(CTest)
    add_subdirectory(../tests tests)
endif()
