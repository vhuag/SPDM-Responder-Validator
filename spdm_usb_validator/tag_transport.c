/**
 *  Copyright Notice:
 *  Copyright 2026 DMTF. All rights reserved.
 *  License: BSD 3-Clause License. For full text see link: https://github.com/DMTF/SPDM-Responder-Validator/blob/main/LICENSE.md
 **/

/* See tag_transport.h. */

#include "tag_transport.h"

#include "library/spdm_secured_message_lib.h"

#define TAG_SIZE 1u

static uint8_t m_plain_tag = 0x00;
static uint8_t m_secured_tag = 0x01;

void tag_transport_set_tags(uint8_t plain_tag, uint8_t secured_tag)
{
    m_plain_tag = plain_tag;
    m_secured_tag = secured_tag;
}

/* No sequence number on the wire: both ends count. */
static uint8_t tag_sequence_number(uint64_t sequence_number, uint8_t *sequence_number_buffer)
{
    (void)sequence_number;
    (void)sequence_number_buffer;
    return 0;
}

static uint32_t tag_max_random_number_count(void)
{
    return 0;
}

static spdm_version_number_t tag_secured_spdm_version(spdm_version_number_t secured_message_version)
{
    return secured_message_version;
}

static void tag_callbacks(libspdm_secured_message_callbacks_t *callbacks)
{
    callbacks->version = LIBSPDM_SECURED_MESSAGE_CALLBACKS_VERSION;
    callbacks->get_sequence_number = tag_sequence_number;
    callbacks->get_max_random_number_count = tag_max_random_number_count;
    callbacks->get_secured_spdm_version = tag_secured_spdm_version;
}

libspdm_return_t tag_transport_encode(void *spdm_context, const uint32_t *session_id,
                                                bool is_app_message, bool is_request_message,
                                                size_t message_size, void *message,
                                                size_t *transport_message_size,
                                                void **transport_message)
{
    libspdm_secured_message_callbacks_t callbacks;
    void *secured_context;
    uint8_t *secured_message;
    size_t secured_message_size;
    libspdm_return_t status;

    if (is_app_message) {
        return LIBSPDM_STATUS_UNSUPPORTED_CAP;
    }
    if (session_id == NULL) {
        if (*transport_message_size < message_size + TAG_SIZE) {
            *transport_message_size = message_size + TAG_SIZE;
            return LIBSPDM_STATUS_BUFFER_TOO_SMALL;
        }
        *transport_message = (uint8_t *)message - TAG_SIZE;
        *(uint8_t *)*transport_message = m_plain_tag;
        *transport_message_size = message_size + TAG_SIZE;
        return LIBSPDM_STATUS_SUCCESS;
    }

    secured_context = libspdm_get_secured_message_context_via_session_id(spdm_context, *session_id);
    if (secured_context == NULL || *transport_message_size <= TAG_SIZE) {
        return LIBSPDM_STATUS_UNSUPPORTED_CAP;
    }
    tag_callbacks(&callbacks);
    secured_message = (uint8_t *)*transport_message + TAG_SIZE;
    secured_message_size = *transport_message_size - TAG_SIZE;
    status = libspdm_encode_secured_message(secured_context, *session_id, is_request_message,
                                            message_size, message, &secured_message_size,
                                            secured_message, &callbacks);
    if (LIBSPDM_STATUS_IS_ERROR(status)) {
        return status;
    }
    *(uint8_t *)*transport_message = m_secured_tag;
    *transport_message_size = secured_message_size + TAG_SIZE;
    return LIBSPDM_STATUS_SUCCESS;
}

libspdm_return_t tag_transport_decode(void *spdm_context, uint32_t **session_id,
                                                bool *is_app_message, bool is_request_message,
                                                size_t transport_message_size,
                                                void *transport_message, size_t *message_size,
                                                void **message)
{
    libspdm_secured_message_callbacks_t callbacks;
    libspdm_error_struct_t spdm_error;
    void *secured_context;
    uint8_t *body = (uint8_t *)transport_message + TAG_SIZE;
    uint32_t received_session_id;
    libspdm_return_t status;

    spdm_error.error_code = 0;
    spdm_error.session_id = 0;
    libspdm_set_last_spdm_error_struct(spdm_context, &spdm_error);

    if (session_id == NULL || is_app_message == NULL) {
        return LIBSPDM_STATUS_UNSUPPORTED_CAP;
    }
    *is_app_message = false;
    if (transport_message_size <= TAG_SIZE) {
        return LIBSPDM_STATUS_INVALID_MSG_SIZE;
    }

    if (*(const uint8_t *)transport_message == m_plain_tag) {
        *session_id = NULL;
        *message = body;
        *message_size = transport_message_size - TAG_SIZE;
        return LIBSPDM_STATUS_SUCCESS;
    }
    if (*(const uint8_t *)transport_message == m_secured_tag) {
        if (transport_message_size <= TAG_SIZE + sizeof(uint32_t)) {
            return LIBSPDM_STATUS_INVALID_MSG_SIZE;
        }
        /* The session id stays in the transport buffer for the caller. */
        *session_id = (uint32_t *)(void *)body;
        received_session_id = libspdm_read_uint32(body);
        secured_context =
            libspdm_get_secured_message_context_via_session_id(spdm_context, received_session_id);
        if (secured_context == NULL) {
            spdm_error.error_code = SPDM_ERROR_CODE_INVALID_SESSION;
            spdm_error.session_id = received_session_id;
            libspdm_set_last_spdm_error_struct(spdm_context, &spdm_error);
            return LIBSPDM_STATUS_UNSUPPORTED_CAP;
        }
        tag_callbacks(&callbacks);
        status = libspdm_decode_secured_message(secured_context, received_session_id,
                                                is_request_message,
                                                transport_message_size - TAG_SIZE, body,
                                                message_size, message, &callbacks);
        if (LIBSPDM_STATUS_IS_ERROR(status)) {
            libspdm_secured_message_get_last_spdm_error_struct(secured_context, &spdm_error);
            libspdm_set_last_spdm_error_struct(spdm_context, &spdm_error);
            return status;
        }
        return LIBSPDM_STATUS_SUCCESS;
    }
    return LIBSPDM_STATUS_UNSUPPORTED_CAP;
}
