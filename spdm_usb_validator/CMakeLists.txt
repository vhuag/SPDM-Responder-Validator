cmake_minimum_required(VERSION 3.5)

# Windows only: the USB link is written for WinUSB.

INCLUDE_DIRECTORIES(${LIBSPDM_DIR}/include
                    ${LIBSPDM_DIR}/os_stub/include
                    ${SPDM_RESPONDER_VALIDATOR_DIR}/include
                    ${COMMON_TEST_FRAMEWORK_DIR}/include
)

SET(src_spdm_usb_validator
    spdm_usb_validator.c
    tag_transport.c
    usb_link_winusb.c
)

# The top-level file links every program with the debug DLL C runtime, which only a
# PC with Visual Studio has. For a program that is copied to another PC, configure with
#   -DSPDM_USB_VALIDATOR_STATIC_CRT=ON -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
#   -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
# so that every library is compiled for the static C runtime and this program links it.
OPTION(SPDM_USB_VALIDATOR_STATIC_CRT "Link spdm_usb_validator with the static C runtime" OFF)
if(SPDM_USB_VALIDATOR_STATIC_CRT AND MSVC)
    SET(CMAKE_EXE_LINKER_FLAGS "/NOLOGO /SUBSYSTEM:CONSOLE /MAP /OPT:REF")
    SET(CMAKE_C_STANDARD_LIBRARIES "Kernel32.lib User32.lib Advapi32.lib")
endif()

ADD_EXECUTABLE(spdm_usb_validator ${src_spdm_usb_validator})

TARGET_LINK_LIBRARIES(spdm_usb_validator
    spdm_responder_conformance_test_lib
    common_test_utility_lib
    spdm_requester_lib
    spdm_common_lib
    spdm_secured_message_lib
    spdm_crypt_lib
    spdm_device_secret_lib_null
    ${CRYPTO_LIB_PATHS}
    memlib
    debuglib_null
    malloclib
    rnglib
    platform_lib
    cryptlib_${CRYPTO}
    winusb
    setupapi
    ole32
)
