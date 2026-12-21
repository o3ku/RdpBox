add_compile_definitions(
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

function(rdpbox_prepend_test_runtime_path test_name runtime_target)
    if(WIN32)
        set_tests_properties(${test_name} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:${runtime_target}>"
        )
    endif()
endfunction()

# Shared production sources compiled once for the whole test suite.
# Targets link rdpbox_test_support instead of listing each file again
# (P3-8: removes 123 redundant compilations per full test build).
add_library(rdpbox_test_support STATIC
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpMouseMoveCoalescer.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpModifierSyncTracker.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpInputModifiers.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpInputEventUtil.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBehavior.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendDataObject.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpCursorClassifier.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpPointerAlpha.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpSessionViewBehavior.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpConnectSequence.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpFrameDirtyCopy.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpProcessEventBehavior.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/SessionCollectionBehavior.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/SessionTabBehavior.cpp
    ${CMAKE_SOURCE_DIR}/src/common/AppPaths.cpp
    ${CMAKE_SOURCE_DIR}/src/common/PasswordProtection.cpp
    ${CMAKE_SOURCE_DIR}/src/common/profiles/ProfileRepository.cpp
    ${CMAKE_SOURCE_DIR}/src/common/PasswordProtectionStartup.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ConnectionLaunchArgs.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/WindowFrameMetrics.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/BrowserTabBehavior.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/ParentResizeForwarder.cpp
)

target_include_directories(rdpbox_test_support PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(rdpbox_test_support PRIVATE
    nlohmann_json::nlohmann_json
    freerdp
    freerdp-client
    winpr
)

# ParentResizeForwarder/BrowserTabBar include afx; static-lib objects are
# pulled lazily, so only the MFC-aware consumers actually link MFC.
target_compile_definitions(rdpbox_test_support PRIVATE _AFXDLL)

# freerdp 3.19 vcpkg layout keeps headers under freerdp3/ (see src/CMakeLists).
get_target_property(RDPBOX_TEST_SUPPORT_FREERDP_INCLUDE_DIRS freerdp INTERFACE_INCLUDE_DIRECTORIES)
foreach(_freerdp_include_dir IN LISTS RDPBOX_TEST_SUPPORT_FREERDP_INCLUDE_DIRS)
    if(EXISTS "${_freerdp_include_dir}/freerdp3")
        target_include_directories(rdpbox_test_support PRIVATE "${_freerdp_include_dir}/freerdp3")
    endif()
endforeach()

add_executable(RdpFrameDeliveryTests rdp/RdpFrameDeliveryTests.cpp)
target_link_libraries(RdpFrameDeliveryTests PRIVATE rdpbox_test_support)
add_test(NAME RdpFrameDeliveryTests COMMAND RdpFrameDeliveryTests)

add_executable(RdpFrameDirtyCopyTests rdp/RdpFrameDirtyCopyTests.cpp)
target_link_libraries(RdpFrameDirtyCopyTests PRIVATE rdpbox_test_support)
add_test(NAME RdpFrameDirtyCopyTests COMMAND RdpFrameDirtyCopyTests)

add_executable(RdpFrameWakeupTests rdp/RdpFrameWakeupTests.cpp)
target_include_directories(RdpFrameWakeupTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME RdpFrameWakeupTests COMMAND RdpFrameWakeupTests)

add_executable(RdpResizeBurstTrackerTests
    rdp/RdpResizeBurstTrackerTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpResizeBurstTracker.cpp
)

target_include_directories(RdpResizeBurstTrackerTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpResizeBurstTrackerTests COMMAND RdpResizeBurstTrackerTests)

add_executable(FreeRdpProcessHandoverTests
    rdp/FreeRdpProcessHandoverTests.cpp
)

target_include_directories(FreeRdpProcessHandoverTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME FreeRdpProcessHandoverTests COMMAND FreeRdpProcessHandoverTests)

add_executable(RdpNativeGdiGateTests
    rdp/RdpNativeGdiGateTests.cpp
)

target_include_directories(RdpNativeGdiGateTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpNativeGdiGateTests COMMAND RdpNativeGdiGateTests)

# Both new tests include FreeRdpProcess.h, which pulls winpr headers: resolve
# them from the freerdp target like WindowsClipboardDataObjectTests does.
get_target_property(HANDOVER_FREERDP_INCLUDE_DIRS freerdp INTERFACE_INCLUDE_DIRECTORIES)
foreach(_freerdp_include_dir IN LISTS HANDOVER_FREERDP_INCLUDE_DIRS)
    if(EXISTS "${_freerdp_include_dir}/freerdp3")
        target_include_directories(FreeRdpProcessHandoverTests PRIVATE "${_freerdp_include_dir}/freerdp3")
        target_include_directories(RdpNativeGdiGateTests PRIVATE "${_freerdp_include_dir}/freerdp3")
    endif()
endforeach()
target_link_libraries(FreeRdpProcessHandoverTests PRIVATE winpr)
target_link_libraries(RdpNativeGdiGateTests PRIVATE freerdp freerdp-client winpr)

add_executable(RdpMouseMoveCoalescerTests
    rdp/RdpMouseMoveCoalescerTests.cpp
)
target_link_libraries(RdpMouseMoveCoalescerTests PRIVATE rdpbox_test_support)

target_include_directories(RdpMouseMoveCoalescerTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpMouseMoveCoalescerTests COMMAND RdpMouseMoveCoalescerTests)

add_executable(RdpModifierSyncTrackerTests
    rdp/RdpModifierSyncTrackerTests.cpp
)
target_link_libraries(RdpModifierSyncTrackerTests PRIVATE rdpbox_test_support)

target_include_directories(RdpModifierSyncTrackerTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpModifierSyncTrackerTests COMMAND RdpModifierSyncTrackerTests)

add_executable(RdpConnectSequenceTests rdp/RdpConnectSequenceTests.cpp)
target_link_libraries(RdpConnectSequenceTests PRIVATE rdpbox_test_support)
target_include_directories(RdpConnectSequenceTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME RdpConnectSequenceTests COMMAND RdpConnectSequenceTests)

add_executable(RustDeskCryptoTests
    rdp/RustDeskCryptoTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskCrypto.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskProto.cpp
)
target_include_directories(RustDeskCryptoTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(RustDeskCryptoTests PRIVATE OpenSSL::Crypto)
add_test(NAME RustDeskCryptoTests COMMAND RustDeskCryptoTests)

add_executable(RustDeskLocalConfigTests
    rdp/RustDeskLocalConfigTests.cpp
)
target_include_directories(RustDeskLocalConfigTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME RustDeskLocalConfigTests COMMAND RustDeskLocalConfigTests)

add_executable(RustDeskTunnelTests
    rdp/RustDeskTunnelTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnel.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnelWin.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskProto.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskCrypto.cpp
)
target_include_directories(RustDeskTunnelTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(RustDeskTunnelTests PRIVATE OpenSSL::Crypto Ws2_32)
add_test(NAME RustDeskTunnelTests COMMAND RustDeskTunnelTests)

add_executable(RustDeskFakeHbbsTests
    rdp/RustDeskFakeHbbsTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnel.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnelWin.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskProto.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskCrypto.cpp
)
target_include_directories(RustDeskFakeHbbsTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(RustDeskFakeHbbsTests PRIVATE OpenSSL::Crypto Ws2_32)
add_test(NAME RustDeskFakeHbbsTests COMMAND RustDeskFakeHbbsTests)

# Manual PoC against a live peer; built but not registered with ctest.
add_executable(RustDeskTunnelPoc
    rdp/RustDeskTunnelPoc.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnel.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnelWin.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskProto.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskCrypto.cpp
)
target_include_directories(RustDeskTunnelPoc PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(RustDeskTunnelPoc PRIVATE rdpbox_test_support OpenSSL::Crypto Ws2_32)

add_executable(RdpKeyboardInputRouterTests
    rdp/RdpKeyboardInputRouterTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpKeyboardInputRouter.cpp
)
target_link_libraries(RdpKeyboardInputRouterTests PRIVATE rdpbox_test_support)

target_include_directories(RdpKeyboardInputRouterTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(RdpKeyboardInputRouterTests PRIVATE
    User32
)

add_test(NAME RdpKeyboardInputRouterTests COMMAND RdpKeyboardInputRouterTests)

add_executable(RdpKeyboardHookStateTests
    rdp/RdpKeyboardHookStateTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/FreeRdpProcessNative.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/FreeRdpProcess.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpClipboardBridge.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendWindow.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendFiles.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendFormats.cpp
)

target_include_directories(RdpKeyboardHookStateTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpKeyboardHookStateTests COMMAND RdpKeyboardHookStateTests)
# The detach-owner contract test needs the native context and freerdp/winpr headers.
get_target_property(HOOKSTATE_FREERDP_INCLUDE_DIRS freerdp INTERFACE_INCLUDE_DIRECTORIES)
foreach(_freerdp_include_dir IN LISTS HOOKSTATE_FREERDP_INCLUDE_DIRS)
    if(EXISTS "${_freerdp_include_dir}/freerdp3")
        target_include_directories(RdpKeyboardHookStateTests PRIVATE "${_freerdp_include_dir}/freerdp3")
    endif()
endforeach()
target_link_libraries(RdpKeyboardHookStateTests PRIVATE rdpbox_test_support freerdp freerdp-client winpr)

add_executable(RdpFocusNotificationTests
    rdp/RdpFocusNotificationTests.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpFocusNotification.cpp
)

target_include_directories(RdpFocusNotificationTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpFocusNotificationTests COMMAND RdpFocusNotificationTests)

add_executable(ClipboardWindowReadyTests
    rdp/ClipboardWindowReadyTests.cpp
)

target_include_directories(ClipboardWindowReadyTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME ClipboardWindowReadyTests COMMAND ClipboardWindowReadyTests)

add_executable(WindowsClipboardBehaviorTests
    rdp/WindowsClipboardBehaviorTests.cpp
)
target_link_libraries(WindowsClipboardBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(WindowsClipboardBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME WindowsClipboardBehaviorTests COMMAND WindowsClipboardBehaviorTests)

add_executable(WindowsClipboardDataObjectTests
    rdp/WindowsClipboardDataObjectTests.cpp
)
target_link_libraries(WindowsClipboardDataObjectTests PRIVATE rdpbox_test_support)

target_include_directories(WindowsClipboardDataObjectTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

get_target_property(WINDOWS_CLIPBOARD_TEST_FREERDP_INCLUDE_DIRS freerdp INTERFACE_INCLUDE_DIRECTORIES)
foreach(_freerdp_include_dir IN LISTS WINDOWS_CLIPBOARD_TEST_FREERDP_INCLUDE_DIRS)
    if(EXISTS "${_freerdp_include_dir}/freerdp3")
        target_include_directories(WindowsClipboardDataObjectTests PRIVATE "${_freerdp_include_dir}/freerdp3")
    endif()
endforeach()

target_link_libraries(WindowsClipboardDataObjectTests PRIVATE
    freerdp
    freerdp-client
    winpr
    Ole32
)

add_test(NAME WindowsClipboardDataObjectTests COMMAND WindowsClipboardDataObjectTests)

# Acceptance test for the worker/tab hand-over in FreeRdpProcess: it links the
# real FreeRDP client, connects to a refused port and lets stop() race the
# worker. Keep it registered even while it is slow; it is the only test that
# exercises the context ownership rules.
add_executable(FreeRdpStopSmoke
    rdp/FreeRdpStopSmoke.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/FreeRdpProcess.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/FreeRdpProcessNative.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpClipboardBridge.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendWindow.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendFiles.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/WindowsClipboardBackendFormats.cpp
)
target_link_libraries(FreeRdpStopSmoke PRIVATE rdpbox_test_support)

target_include_directories(FreeRdpStopSmoke PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

get_target_property(FREERDP_STOP_SMOKE_FREERDP_INCLUDE_DIRS freerdp INTERFACE_INCLUDE_DIRECTORIES)
foreach(_freerdp_include_dir IN LISTS FREERDP_STOP_SMOKE_FREERDP_INCLUDE_DIRS)
    if(EXISTS "${_freerdp_include_dir}/freerdp3")
        target_include_directories(FreeRdpStopSmoke PRIVATE "${_freerdp_include_dir}/freerdp3")
    endif()
endforeach()

target_link_libraries(FreeRdpStopSmoke PRIVATE
    freerdp
    freerdp-client
    winpr
    nlohmann_json::nlohmann_json
    Ole32
    Shell32
    User32
    Gdi32
)

add_test(NAME FreeRdpStopSmoke COMMAND FreeRdpStopSmoke)

add_executable(RdpCertificatePromptBehaviorTests
    rdp/RdpCertificatePromptBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpCertificatePromptBehavior.cpp
)

target_include_directories(RdpCertificatePromptBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpCertificatePromptBehaviorTests COMMAND RdpCertificatePromptBehaviorTests)

add_executable(FrameBufferMemoryTests
    rdp/FrameBufferMemoryTests.cpp
)

target_include_directories(FrameBufferMemoryTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME FrameBufferMemoryTests COMMAND FrameBufferMemoryTests)

add_executable(RdpInputModifiersTests
    rdp/RdpInputModifiersTests.cpp
)
target_link_libraries(RdpInputModifiersTests PRIVATE rdpbox_test_support)

target_include_directories(RdpInputModifiersTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpInputModifiersTests COMMAND RdpInputModifiersTests)

add_executable(RdpInputEventUtilTests
    rdp/RdpInputEventUtilTests.cpp
)
target_link_libraries(RdpInputEventUtilTests PRIVATE rdpbox_test_support)

target_include_directories(RdpInputEventUtilTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpInputEventUtilTests COMMAND RdpInputEventUtilTests)

add_executable(RdpProcessEventBehaviorTests
    rdp/RdpProcessEventBehaviorTests.cpp
)
target_link_libraries(RdpProcessEventBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(RdpProcessEventBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpProcessEventBehaviorTests COMMAND RdpProcessEventBehaviorTests)

add_executable(RdpProcessEventQueueBehaviorTests
    rdp/RdpProcessEventQueueBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpProcessEventQueueBehavior.cpp
)

target_include_directories(RdpProcessEventQueueBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(RdpProcessEventQueueBehaviorTests PRIVATE
    winpr
)

add_test(NAME RdpProcessEventQueueBehaviorTests COMMAND RdpProcessEventQueueBehaviorTests)

add_executable(RdpCursorClassifierTests
    rdp/RdpCursorClassifierTests.cpp
)
target_link_libraries(RdpCursorClassifierTests PRIVATE rdpbox_test_support)

target_include_directories(RdpCursorClassifierTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(RdpCursorClassifierTests PRIVATE
    User32
    Gdi32
)

add_test(NAME RdpCursorClassifierTests COMMAND RdpCursorClassifierTests)

add_executable(RdpResumeRecoveryTests
    rdp/RdpResumeRecoveryTests.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpResumeRecovery.cpp
)

target_include_directories(RdpResumeRecoveryTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpResumeRecoveryTests COMMAND RdpResumeRecoveryTests)

add_executable(RdpReconnectInteractionTests
    rdp/RdpReconnectInteractionTests.cpp
)

target_include_directories(RdpReconnectInteractionTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpReconnectInteractionTests COMMAND RdpReconnectInteractionTests)

add_executable(RdpResolutionRecoveryTests
    rdp/RdpResolutionRecoveryTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpResolutionRecovery.cpp
)

target_include_directories(RdpResolutionRecoveryTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpResolutionRecoveryTests COMMAND RdpResolutionRecoveryTests)

add_executable(RdpSessionAutoReconnectTests
    rdp/RdpSessionAutoReconnectTests.cpp
)

target_include_directories(RdpSessionAutoReconnectTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpSessionAutoReconnectTests COMMAND RdpSessionAutoReconnectTests)

add_executable(RdpSessionViewBehaviorTests
    rdp/RdpSessionViewBehaviorTests.cpp
)
target_link_libraries(RdpSessionViewBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(RdpSessionViewBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpSessionViewBehaviorTests COMMAND RdpSessionViewBehaviorTests)

add_executable(RdpSessionMouseStateTests
    rdp/RdpSessionMouseStateTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpSessionMouseState.cpp
)
target_link_libraries(RdpSessionMouseStateTests PRIVATE rdpbox_test_support)

target_include_directories(RdpSessionMouseStateTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpSessionMouseStateTests COMMAND RdpSessionMouseStateTests)

add_executable(RdpRemoteCursorStateTests
    rdp/RdpRemoteCursorStateTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpRemoteCursorState.cpp
)

target_include_directories(RdpRemoteCursorStateTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpRemoteCursorStateTests COMMAND RdpRemoteCursorStateTests)

add_executable(RdpReservedShortcutTrackerTests
    rdp/RdpReservedShortcutTrackerTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpReservedShortcutTracker.cpp
)

target_include_directories(RdpReservedShortcutTrackerTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME RdpReservedShortcutTrackerTests COMMAND RdpReservedShortcutTrackerTests)

add_executable(SessionResumePolicyTests
    session/SessionResumePolicyTests.cpp
)

target_include_directories(SessionResumePolicyTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME SessionResumePolicyTests COMMAND SessionResumePolicyTests)

add_executable(SessionCollectionBehaviorTests
    session/SessionCollectionBehaviorTests.cpp
)
target_link_libraries(SessionCollectionBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(SessionCollectionBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME SessionCollectionBehaviorTests COMMAND SessionCollectionBehaviorTests)

add_executable(SessionTabBehaviorTests
    session/SessionTabBehaviorTests.cpp
)
target_link_libraries(SessionTabBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(SessionTabBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME SessionTabBehaviorTests COMMAND SessionTabBehaviorTests)

add_executable(SessionManagerIntegrationTests
    session/SessionManagerIntegrationTests.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/session/SessionManager.cpp
)
target_link_libraries(SessionManagerIntegrationTests PRIVATE rdpbox_test_support)

target_include_directories(SessionManagerIntegrationTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(SessionManagerIntegrationTests PRIVATE
    winpr
    cjson
    Bcrypt
    Crypt32
    Ole32
    Shell32
)

add_test(NAME SessionManagerIntegrationTests COMMAND SessionManagerIntegrationTests)

add_executable(ProfileRepositoryTests
    profiles/ProfileRepositoryTests.cpp
)
target_link_libraries(ProfileRepositoryTests PRIVATE rdpbox_test_support)

target_include_directories(ProfileRepositoryTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(ProfileRepositoryTests PRIVATE
    cjson
    Bcrypt
    Crypt32
    Ole32
    Shell32
)

add_test(NAME ProfileRepositoryTests COMMAND ProfileRepositoryTests)

add_executable(Win32StringTests
    common/Win32StringTests.cpp
)

target_include_directories(Win32StringTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(Win32StringTests PRIVATE
    Ole32
)

add_test(NAME Win32StringTests COMMAND Win32StringTests)

add_executable(PasswordProtectionTests
    common/PasswordProtectionTests.cpp
)
target_link_libraries(PasswordProtectionTests PRIVATE rdpbox_test_support)

target_include_directories(PasswordProtectionTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(PasswordProtectionTests PRIVATE
    Bcrypt
    Crypt32
)

add_test(NAME PasswordProtectionTests COMMAND PasswordProtectionTests)

add_executable(PasswordProtectionStartupTests
    common/PasswordProtectionStartupTests.cpp
)
target_link_libraries(PasswordProtectionStartupTests PRIVATE rdpbox_test_support)

target_include_directories(PasswordProtectionStartupTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(PasswordProtectionStartupTests PRIVATE
    nlohmann_json::nlohmann_json
    Bcrypt
    Crypt32
    Shell32
)

add_test(NAME PasswordProtectionStartupTests COMMAND PasswordProtectionStartupTests)

add_executable(ProfileNativeTypesTests
    common/ProfileNativeTypesTests.cpp
)

target_include_directories(ProfileNativeTypesTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME ProfileNativeTypesTests COMMAND ProfileNativeTypesTests)

add_executable(ConnectionLaunchArgsTests
    common/ConnectionLaunchArgsTests.cpp
)
target_link_libraries(ConnectionLaunchArgsTests PRIVATE rdpbox_test_support)

target_include_directories(ConnectionLaunchArgsTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME ConnectionLaunchArgsTests COMMAND ConnectionLaunchArgsTests)

add_executable(UpdateClientTests
    common/UpdateClientTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/UpdateClient.cpp
)
target_link_libraries(UpdateClientTests PRIVATE rdpbox_test_support)

target_include_directories(UpdateClientTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(UpdateClientTests PRIVATE
    nlohmann_json::nlohmann_json
    Shell32
)

if(WIN32)
    target_link_libraries(UpdateClientTests PRIVATE Bcrypt)
endif()

add_test(NAME UpdateClientTests COMMAND UpdateClientTests)

add_executable(AppPathsTests
    common/AppPathsTests.cpp
)
target_link_libraries(AppPathsTests PRIVATE rdpbox_test_support)

target_include_directories(AppPathsTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(AppPathsTests PRIVATE
    nlohmann_json::nlohmann_json
    Shell32
)

add_test(NAME AppPathsTests COMMAND AppPathsTests)

add_executable(AppPersistenceSmokeTests
    smoke/AppPersistenceSmokeTests.cpp
)
target_link_libraries(AppPersistenceSmokeTests PRIVATE rdpbox_test_support)

target_include_directories(AppPersistenceSmokeTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(AppPersistenceSmokeTests PRIVATE
    nlohmann_json::nlohmann_json
    cjson
    Bcrypt
    Crypt32
    Ole32
    Shell32
)

add_test(NAME AppPersistenceSmokeTests COMMAND AppPersistenceSmokeTests)

add_executable(WindowFrameMetricsTests
    ui/WindowFrameMetricsTests.cpp
)
target_link_libraries(WindowFrameMetricsTests PRIVATE rdpbox_test_support)

target_include_directories(WindowFrameMetricsTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME WindowFrameMetricsTests COMMAND WindowFrameMetricsTests)

add_executable(WindowStateScalingTests
    ui/WindowStateScalingTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/WindowStateScaling.cpp
)

target_include_directories(WindowStateScalingTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME WindowStateScalingTests COMMAND WindowStateScalingTests)

add_executable(Win10ThemeTests
    ui/Win10ThemeTests.cpp
)

target_include_directories(Win10ThemeTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME Win10ThemeTests COMMAND Win10ThemeTests)

add_executable(MainWindowActivationTests
    ui/MainWindowActivationTests.cpp
)

target_include_directories(MainWindowActivationTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowActivationTests COMMAND MainWindowActivationTests)

add_executable(MainWindowShortcutsTests
    ui/MainWindowShortcutsTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/MainWindowShortcuts.cpp
)

target_include_directories(MainWindowShortcutsTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowShortcutsTests COMMAND MainWindowShortcutsTests)

add_executable(MainWindowStatePersistenceTests
    ui/MainWindowStatePersistenceTests.cpp
)

target_include_directories(MainWindowStatePersistenceTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowStatePersistenceTests COMMAND MainWindowStatePersistenceTests)

add_executable(MainWindowTabBehaviorTests
    ui/MainWindowTabBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/MainWindowTabBehavior.cpp
)

target_include_directories(MainWindowTabBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowTabBehaviorTests COMMAND MainWindowTabBehaviorTests)

add_executable(MainWindowSessionBehaviorTests
    ui/MainWindowSessionBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/MainWindowSessionBehavior.cpp
)

target_include_directories(MainWindowSessionBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowSessionBehaviorTests COMMAND MainWindowSessionBehaviorTests)

add_executable(MainWindowUpdateBehaviorTests
    ui/MainWindowUpdateBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/MainWindowUpdateBehavior.cpp
)

target_include_directories(MainWindowUpdateBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowUpdateBehaviorTests COMMAND MainWindowUpdateBehaviorTests)

add_executable(MainWindowLayoutBehaviorTests
    ui/MainWindowLayoutBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/MainWindowLayoutBehavior.cpp
)
target_link_libraries(MainWindowLayoutBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(MainWindowLayoutBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME MainWindowLayoutBehaviorTests COMMAND MainWindowLayoutBehaviorTests)

add_executable(ConnectionListBehaviorTests
    ui/ConnectionListBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/ConnectionListBehavior.cpp
)

target_include_directories(ConnectionListBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME ConnectionListBehaviorTests COMMAND ConnectionListBehaviorTests)

add_executable(ProfileEditBehaviorTests
    ui/ProfileEditBehaviorTests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/ui/ProfileEditBehavior.cpp
)
# profileCopyText uses profileAddressLines from ProfileRepository.cpp.
target_link_libraries(ProfileEditBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(ProfileEditBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME ProfileEditBehaviorTests COMMAND ProfileEditBehaviorTests)

add_executable(BrowserTabBehaviorTests
    ui/BrowserTabBehaviorTests.cpp
)
target_link_libraries(BrowserTabBehaviorTests PRIVATE rdpbox_test_support)

target_include_directories(BrowserTabBehaviorTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

add_test(NAME BrowserTabBehaviorTests COMMAND BrowserTabBehaviorTests)

add_executable(BrowserTabBarTests
    ui/BrowserTabBarTests.cpp
    ${CMAKE_SOURCE_DIR}/src/mfcui/BrowserTabBar.cpp
)
target_link_libraries(BrowserTabBarTests PRIVATE rdpbox_test_support)

target_include_directories(BrowserTabBarTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_definitions(BrowserTabBarTests PRIVATE
    _AFXDLL
)

target_link_libraries(BrowserTabBarTests PRIVATE
    Comctl32
    UxTheme
)

add_test(NAME BrowserTabBarTests COMMAND BrowserTabBarTests)

add_executable(ParentResizeForwarderTests
    ui/ParentResizeForwarderTests.cpp
)
target_link_libraries(ParentResizeForwarderTests PRIVATE rdpbox_test_support)

target_include_directories(ParentResizeForwarderTests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_definitions(ParentResizeForwarderTests PRIVATE
    _AFXDLL
)

add_test(NAME ParentResizeForwarderTests COMMAND ParentResizeForwarderTests)

if(RDPBOX_BUILD_QT)
    add_executable(QtWindowChromeBehaviorTests
        qt/QtWindowChromeBehaviorTests.cpp
        ${CMAKE_SOURCE_DIR}/src/qtui/QtWindowChromeBehavior.cpp
    )

    target_include_directories(QtWindowChromeBehaviorTests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )

    target_link_libraries(QtWindowChromeBehaviorTests PRIVATE
        Qt5::Core
    )

    add_test(NAME QtWindowChromeBehaviorTests COMMAND QtWindowChromeBehaviorTests)
    rdpbox_prepend_test_runtime_path(QtWindowChromeBehaviorTests Qt5::Core)

    add_executable(QtShortcutSettingsTests
        qt/QtShortcutSettingsTests.cpp
        ${CMAKE_SOURCE_DIR}/src/qtui/QtShortcutSettings.cpp
        ${CMAKE_SOURCE_DIR}/src/common/ui/MainWindowShortcuts.cpp
    )

    target_include_directories(QtShortcutSettingsTests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )

    target_link_libraries(QtShortcutSettingsTests PRIVATE
        Qt5::Core
        Qt5::Gui
    )

    add_test(NAME QtShortcutSettingsTests COMMAND QtShortcutSettingsTests)
    rdpbox_prepend_test_runtime_path(QtShortcutSettingsTests Qt5::Core Qt5::Gui)

    add_executable(QtRdpKeyboardInputTests qt/QtRdpKeyboardInputTests.cpp)
    target_include_directories(QtRdpKeyboardInputTests PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(QtRdpKeyboardInputTests PRIVATE rdpbox_test_support Qt5::Gui)
    add_test(NAME QtRdpKeyboardInputTests COMMAND QtRdpKeyboardInputTests)
    rdpbox_prepend_test_runtime_path(QtRdpKeyboardInputTests Qt5::Core)

    get_target_property(RDPBOX_SESSION_TEST_SOURCES FreeRdpStopSmoke SOURCES)
    list(REMOVE_ITEM RDPBOX_SESSION_TEST_SOURCES rdp/FreeRdpStopSmoke.cpp)
    add_library(rdpbox_session_test_support STATIC
        ${RDPBOX_SESSION_TEST_SOURCES}
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpKeyboardInputRouter.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpKeyboardPhysicalProbing.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpSessionKeyboardHook.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpSessionKeyboardState.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpReservedShortcutTracker.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpSessionMouseState.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpRemoteCursorState.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpResizeBurstTracker.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpResolutionRecovery.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpCertificatePromptBehavior.cpp
        ${CMAKE_SOURCE_DIR}/src/common/ui/MainWindowShortcuts.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RdpConnectSequence.cpp
        ${CMAKE_SOURCE_DIR}/src/common/profiles/ProfileRepository.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnel.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskTunnelWin.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskProto.cpp
        ${CMAKE_SOURCE_DIR}/src/common/rdp/RustDeskCrypto.cpp
    )
    target_include_directories(rdpbox_session_test_support PUBLIC
        ${CMAKE_SOURCE_DIR}/src ${FREERDP_STOP_SMOKE_FREERDP_INCLUDE_DIRS})
    foreach(_freerdp_include_dir IN LISTS FREERDP_STOP_SMOKE_FREERDP_INCLUDE_DIRS)
        if(EXISTS "${_freerdp_include_dir}/freerdp3")
            target_include_directories(rdpbox_session_test_support PUBLIC "${_freerdp_include_dir}/freerdp3")
        endif()
    endforeach()
    target_link_libraries(rdpbox_session_test_support PUBLIC
        rdpbox_test_support freerdp freerdp-client winpr nlohmann_json::nlohmann_json
        Ole32 Shell32 User32 Gdi32)

    add_executable(QtRdpCursorLifecycleTests
        qt/QtRdpCursorLifecycleTests.cpp
        ${CMAKE_SOURCE_DIR}/src/qtui/QtRdpSessionWidget.h
        ${CMAKE_SOURCE_DIR}/src/qtui/QtRdpSessionWidget.cpp
        ${CMAKE_SOURCE_DIR}/src/qtui/QtShortcutSettings.cpp)
    set_target_properties(QtRdpCursorLifecycleTests PROPERTIES AUTOMOC ON)
    target_link_libraries(QtRdpCursorLifecycleTests PRIVATE rdpbox_session_test_support Qt5::Widgets OpenSSL::Crypto Ws2_32)
    add_test(NAME QtRdpCursorLifecycleTests COMMAND QtRdpCursorLifecycleTests)
    rdpbox_prepend_test_runtime_path(QtRdpCursorLifecycleTests Qt5::Widgets)
    add_test(NAME QtRdpCursorLifecycleStop COMMAND QtRdpCursorLifecycleTests stop)
    add_test(NAME QtRdpCursorLifecycleLate COMMAND QtRdpCursorLifecycleTests late)
    rdpbox_prepend_test_runtime_path(QtRdpCursorLifecycleStop Qt5::Widgets)
    rdpbox_prepend_test_runtime_path(QtRdpCursorLifecycleLate Qt5::Widgets)
    add_test(NAME QtRdpFrameLifecycleTests COMMAND QtRdpCursorLifecycleTests frames)
    rdpbox_prepend_test_runtime_path(QtRdpFrameLifecycleTests Qt5::Widgets)

    if(RDPBOX_BUILD_LEGACY)
        add_executable(MfcRdpCursorLifecycleTests
            rdp/MfcRdpCursorLifecycleTests.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpSessionView.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpSessionViewInput.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpSessionViewMessages.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpSessionViewRendering.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpFocusNotification.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpProcessEventQueueBehavior.cpp
            ${CMAKE_SOURCE_DIR}/src/mfcui/session/RdpResumeRecovery.cpp)
        target_compile_definitions(MfcRdpCursorLifecycleTests PRIVATE _AFXDLL)
        target_link_libraries(MfcRdpCursorLifecycleTests PRIVATE rdpbox_session_test_support Imm32 Msimg32)
        add_test(NAME MfcRdpCursorLifecycleTests COMMAND MfcRdpCursorLifecycleTests)
        add_test(NAME MfcRdpCursorLifecycleCustom COMMAND MfcRdpCursorLifecycleTests custom)
        add_test(NAME MfcRdpCursorLifecyclePaint COMMAND MfcRdpCursorLifecycleTests paint)
        add_test(NAME MfcRdpFrameLifecycleTests COMMAND MfcRdpCursorLifecycleTests frames)
    endif()
endif()
