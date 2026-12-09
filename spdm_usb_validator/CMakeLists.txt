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
