/**
 *  Copyright Notice:
 *  Copyright 2026 DMTF. All rights reserved.
 *  License: BSD 3-Clause License. For full text see link: https://github.com/DMTF/SPDM-Responder-Validator/blob/main/LICENSE.md
 **/

/* A transport for devices that mark each message with one tag byte:
 *
 *   [plain tag][SPDM message]                  outside a session
 *   [secured tag][secured message, DSP0277]    inside a session
 *
 * The secured message has no sequence number field and no random padding
 * (both counts are 0, as in the PCI DOE binding):
 *
 *   [session id 4][length 2][ application length 2 | SPDM message ][MAC 16]
 *                           '------- encrypted (AEAD) ------------'
 */

#ifndef __TAG_TRANSPORT_H__
#define __TAG_TRANSPORT_H__

#include "library/spdm_common_lib.h"

/* Room libspdm leaves before and after a message for this transport:
 * tag, session id, length, application length; then the MAC. */
#define TAG_TRANSPORT_HEADER_SIZE (1u + 4u + 2u + 2u)
#define TAG_TRANSPORT_TAIL_SIZE 16u

void tag_transport_set_tags(uint8_t plain_tag, uint8_t secured_tag);

libspdm_return_t tag_transport_encode(void *spdm_context, const uint32_t *session_id,
                                      bool is_app_message, bool is_request_message,
                                      size_t message_size, void *message,
                                      size_t *transport_message_size, void **transport_message);

libspdm_return_t tag_transport_decode(void *spdm_context, uint32_t **session_id,
                                      bool *is_app_message, bool is_request_message,
                                      size_t transport_message_size, void *transport_message,
                                      size_t *message_size, void **message);

#endif
