/**
 *  Copyright Notice:
 *  Copyright 2026 DMTF. All rights reserved.
 *  License: BSD 3-Clause License. For full text see link: https://github.com/DMTF/SPDM-Responder-Validator/blob/main/LICENSE.md
 **/

/* Runs the conformance tests against an SPDM Responder behind a USB bulk
 * endpoint pair.
 *
 * There is no standard binding of SPDM to USB bulk transfers, so a device
 * carries SPDM messages in transfers of its own design. This program covers
 * the common shape: one OUT transfer per request and one IN transfer per
 * response, each with a fixed run of bytes before the SPDM message.
 *
 *   request transfer:  [request prefix][SPDM request]
 *   response transfer: [response prefix][SPDM response]
 *
 * Both prefixes are given on the command line and may be empty. A response
 * that does not start with the response prefix is a failed receive; a device
 * that puts a status there reports its errors that way.
 *
 * What follows the prefix is one of two things. Without tags it is the SPDM
 * message itself, and no session can be tested. With tags (tag_transport.h)
 * it is a tag byte and then the SPDM message or, in a session, the secured
 * message. */

#include "library/spdm_requester_lib.h"
#include "library/spdm_responder_conformance_test_lib.h"
#include "usb_link.h"
#include "tag_transport.h"

#define MAX_PREFIX 16
#define MAX_MESSAGE_LIMIT 0x10000
#define DEFAULT_TRANSFER_SIZE 0x1200
#define DEFAULT_MAX_MESSAGE 0x3000
#define TEST_LOG "test.log"

typedef struct {
    uint8_t bytes[MAX_PREFIX];
    size_t size;
} prefix_t;

static prefix_t m_request_prefix;
static prefix_t m_response_prefix;
/* Largest SPDM message; one longer than m_transfer_size travels in chunks. */
static uint32_t m_max_message = DEFAULT_MAX_MESSAGE;
/* Largest SPDM message, or chunk of one, in a transfer. */
static uint32_t m_transfer_size = DEFAULT_TRANSFER_SIZE;
/* What the transport adds around it. */
static uint32_t m_overhead;
static bool m_use_tags;
static bool m_trace;
static bool m_reply_owed;
static unsigned m_round_trips;

#define BUFFER_SIZE (MAX_MESSAGE_LIMIT + TAG_TRANSPORT_HEADER_SIZE + TAG_TRANSPORT_TAIL_SIZE)
static uint8_t m_sender_buffer[BUFFER_SIZE];
static uint8_t m_receiver_buffer[BUFFER_SIZE];
static uint8_t m_frame[MAX_PREFIX + BUFFER_SIZE];

static void trace(const char *direction, const uint8_t *data, size_t size)
{
    size_t index;

    if (!m_trace) {
        return;
    }
    printf("%s %5u bytes:", direction, (unsigned)size);
    for (index = 0; index < size && index < 24; index++) {
        printf(" %02x", data[index]);
    }
    printf(size > 24 ? " ...\n" : "\n");
}

static libspdm_return_t device_send(void *context, size_t message_size, const void *message,
                                    uint64_t timeout)
{
    size_t ignored;

    (void)context;
    (void)timeout;
    if (message_size > m_transfer_size + m_overhead) {
        return LIBSPDM_STATUS_SEND_FAIL;
    }
    /* A response nobody read would be taken for the answer to this request. */
    if (m_reply_owed) {
        usb_link_read(m_frame, sizeof(m_frame), &ignored);
    }
    memcpy(m_frame, m_request_prefix.bytes, m_request_prefix.size);
    memcpy(m_frame + m_request_prefix.size, message, message_size);
    trace("request ", message, message_size);
    if (!usb_link_write(m_frame, m_request_prefix.size + message_size)) {
        printf("send failed: %s\n", usb_link_error());
        return LIBSPDM_STATUS_SEND_FAIL;
    }
    m_reply_owed = true;
    return LIBSPDM_STATUS_SUCCESS;
}

static libspdm_return_t device_receive(void *context, size_t *message_size, void **message,
                                       uint64_t timeout)
{
    size_t size = 0;

    (void)context;
    (void)timeout;
    m_reply_owed = false;
    if (!usb_link_read(m_frame, sizeof(m_frame), &size)) {
        printf("receive failed: %s\n", usb_link_error());
        return LIBSPDM_STATUS_RECEIVE_FAIL;
    }
    if (size < m_response_prefix.size ||
        memcmp(m_frame, m_response_prefix.bytes, m_response_prefix.size) != 0) {
        trace("refused ", m_frame, size);
        return LIBSPDM_STATUS_RECEIVE_FAIL;
    }
    size -= m_response_prefix.size;
    if (size > m_transfer_size + m_overhead) {
        return LIBSPDM_STATUS_RECEIVE_FAIL;
    }
    memcpy(*message, m_frame + m_response_prefix.size, size);
    *message_size = size;
    m_round_trips++;
    trace("response", (const uint8_t *)*message, size);
    return LIBSPDM_STATUS_SUCCESS;
}

static libspdm_return_t acquire_sender_buffer(void *context, void **buffer)
{
    (void)context;
    *buffer = m_sender_buffer;
    return LIBSPDM_STATUS_SUCCESS;
}

static libspdm_return_t acquire_receiver_buffer(void *context, void **buffer)
{
    (void)context;
    *buffer = m_receiver_buffer;
    return LIBSPDM_STATUS_SUCCESS;
}

static void release_buffer(void *context, const void *buffer)
{
    (void)context;
    (void)buffer;
}

/* Without tags: the SPDM message is the transfer payload as it is, and there
 * is no way to mark a secured message. */
static libspdm_return_t transport_encode(void *context, const uint32_t *session_id,
                                         bool is_app_message, bool is_request_message,
                                         size_t message_size, void *message,
                                         size_t *transport_message_size, void **transport_message)
{
    (void)context;
    (void)is_app_message;
    (void)is_request_message;
    if (session_id != NULL) {
        return LIBSPDM_STATUS_UNSUPPORTED_CAP;
    }
    *transport_message = message;
    *transport_message_size = message_size;
    return LIBSPDM_STATUS_SUCCESS;
}

static libspdm_return_t transport_decode(void *context, uint32_t **session_id,
                                         bool *is_app_message, bool is_request_message,
                                         size_t transport_message_size, void *transport_message,
                                         size_t *message_size, void **message)
{
    (void)context;
    (void)is_request_message;
    *session_id = NULL;
    *is_app_message = false;
    *message = transport_message;
    *message_size = transport_message_size;
    return LIBSPDM_STATUS_SUCCESS;
}

static bool parse_number(const char *text, unsigned long limit, unsigned long *value)
{
    char *end;

    *value = strtoul(text, &end, 16);
    return end != text && *end == 0 && *value <= limit;
}

/* "c0", "0000", "c0,01", "" */
static bool parse_prefix(const char *text, prefix_t *prefix)
{
    unsigned value;
    int used;

    prefix->size = 0;
    while (*text != 0) {
        if (*text == ',' || *text == ' ' || *text == ':') {
            text++;
            continue;
        }
        if (prefix->size == MAX_PREFIX || sscanf(text, "%2x%n", &value, &used) != 1 || used != 2) {
            return false;
        }
        prefix->bytes[prefix->size++] = (uint8_t)value;
        text += 2;
    }
    return true;
}

static void usage(void)
{
    printf(
        "spdm_usb_validator --vid <hex> --pid <hex> [options]\n"
        "spdm_usb_validator --path <device interface path> [options]\n"
        "\n"
        "  --out-ep <hex>            bulk OUT endpoint address (default 01)\n"
        "  --in-ep <hex>             bulk IN endpoint address (default 81)\n"
        "  --request-prefix <hex>    bytes sent before each SPDM request (default none)\n"
        "  --response-prefix <hex>   bytes a response starts with, removed before the\n"
        "                            SPDM response; anything else is a failed receive\n"
        "  --plain-tag <hex>         one byte before each SPDM message, after the prefix\n"
        "  --secured-tag <hex>       the same before a secured message; give both tags\n"
        "                            to test sessions (default: no tags, no sessions)\n"
        "  --transfer-size <hex>     largest SPDM message, or chunk, in one transfer\n"
        "                            (default 1200)\n"
        "  --max-message <hex>       largest SPDM message, sent in chunks when it is\n"
        "                            longer than the transfer size (default 3000)\n"
        "  --timeout-ms <decimal>    per transfer (default 5000)\n"
        "  --group <decimal>         run only this test group; may be repeated\n"
        "  --trace                   print each message\n"
        "\n"
        "The device must have WinUSB as its driver. Results are written to " TEST_LOG ".\n");
}

#define MAX_GROUPS 32
static common_test_group_config_t m_group_configs[MAX_GROUPS + 1];
static common_test_suite_config_t m_suite_config = { "selected groups", m_group_configs };

/* The totals the test framework wrote, and how many test cases it could not
 * test: a case whose setup fails is recorded as not tested, whether the
 * Responder lacks the capability or does not answer at all. */
static bool read_totals(unsigned *pass, unsigned *fail, unsigned *not_tested)
{
    FILE *log = fopen(TEST_LOG, "r");
    char line[512];
    bool found = false;

    if (log == NULL) {
        return false;
    }
    while (fgets(line, sizeof(line), log) != NULL) {
        const char *totals = strstr(line, ") - pass: ");
        if (strncmp(line, "test suite (", 12) == 0 && totals != NULL &&
            sscanf(totals, ") - pass: %u, fail: %u", pass, fail) == 2) {
            found = true;
        }
        if (strstr(line, " - NOT_TESTED ") != NULL) {
            (*not_tested)++;
        }
        if (strncmp(line, "test group ", 11) == 0 && totals != NULL) {
            printf("%s", line);
        }
    }
    fclose(log);
    return found;
}

int main(int argc, char *argv[])
{
    usb_link_config_t link = { NULL, 0, 0, 0x01, 0x81, 5000 };
    const common_test_suite_config_t *suite_config = NULL;
    size_t group_count = 0;
    bool have_vid = false;
    bool have_pid = false;
    bool have_plain_tag = false;
    bool have_secured_tag = false;
    uint8_t plain_tag = 0;
    uint8_t secured_tag = 0;
    uint32_t header_size = 0;
    uint32_t tail_size = 0;
    unsigned long number;
    void *context;
    void *scratch;
    size_t scratch_size;
    unsigned pass = 0;
    unsigned fail = 0;
    unsigned not_tested = 0;
    int index;

    for (index = 1; index < argc; index++) {
        const char *option = argv[index];
        const char *value = index + 1 < argc ? argv[index + 1] : NULL;
        bool good = true;

        if (strcmp(option, "--trace") == 0) {
            m_trace = true;
            continue;
        }
        if (strcmp(option, "--help") == 0 || strcmp(option, "-h") == 0) {
            usage();
            return 0;
        }
        if (value == NULL) {
            printf("%s needs a value\n\n", option);
            usage();
            return 2;
        }
        index++;
        if (strcmp(option, "--vid") == 0) {
            good = parse_number(value, 0xFFFF, &number);
            link.vid = (uint16_t)number;
            have_vid = true;
        } else if (strcmp(option, "--pid") == 0) {
            good = parse_number(value, 0xFFFF, &number);
            link.pid = (uint16_t)number;
            have_pid = true;
        } else if (strcmp(option, "--path") == 0) {
            link.path = value;
        } else if (strcmp(option, "--out-ep") == 0) {
            good = parse_number(value, 0x7F, &number);
            link.out_endpoint = (uint8_t)number;
        } else if (strcmp(option, "--in-ep") == 0) {
            good = parse_number(value, 0xFF, &number) && (number & 0x80) != 0;
            link.in_endpoint = (uint8_t)number;
        } else if (strcmp(option, "--request-prefix") == 0) {
            good = parse_prefix(value, &m_request_prefix);
        } else if (strcmp(option, "--response-prefix") == 0) {
            good = parse_prefix(value, &m_response_prefix);
        } else if (strcmp(option, "--plain-tag") == 0) {
            good = parse_number(value, 0xFF, &number);
            plain_tag = (uint8_t)number;
            have_plain_tag = true;
        } else if (strcmp(option, "--secured-tag") == 0) {
            good = parse_number(value, 0xFF, &number);
            secured_tag = (uint8_t)number;
            have_secured_tag = true;
        } else if (strcmp(option, "--transfer-size") == 0) {
            good = parse_number(value, MAX_MESSAGE_LIMIT, &number) && number >= 0x40;
            m_transfer_size = (uint32_t)number;
        } else if (strcmp(option, "--max-message") == 0) {
            good = parse_number(value, MAX_MESSAGE_LIMIT, &number) && number >= 0x40;
            m_max_message = (uint32_t)number;
        } else if (strcmp(option, "--timeout-ms") == 0) {
            link.timeout_ms = (uint32_t)strtoul(value, NULL, 10);
            good = link.timeout_ms != 0;
        } else if (strcmp(option, "--group") == 0) {
            good = group_count < MAX_GROUPS && atoi(value) > 0;
            if (good) {
                m_group_configs[group_count].group_id = (uint32_t)atoi(value);
                m_group_configs[group_count].action = COMMON_TEST_ACTION_RUN;
                m_group_configs[group_count].test_case_configs = NULL;
                group_count++;
                suite_config = &m_suite_config;
            }
        } else {
            printf("unknown option %s\n\n", option);
            usage();
            return 2;
        }
        if (!good) {
            printf("bad value for %s: %s\n", option, value);
            return 2;
        }
    }
    if (link.path == NULL && !(have_vid && have_pid)) {
        usage();
        return 2;
    }
    if (have_plain_tag != have_secured_tag || (have_plain_tag && plain_tag == secured_tag)) {
        printf("give both --plain-tag and --secured-tag, with different values\n");
        return 2;
    }
    if (m_max_message < m_transfer_size) {
        m_max_message = m_transfer_size;
    }
    m_use_tags = have_plain_tag;
    if (m_use_tags) {
        tag_transport_set_tags(plain_tag, secured_tag);
        header_size = TAG_TRANSPORT_HEADER_SIZE;
        tail_size = TAG_TRANSPORT_TAIL_SIZE;
    }
    m_overhead = header_size + tail_size;
    m_group_configs[group_count].group_id = COMMON_TEST_ID_END;

    if (!usb_link_open(&link)) {
        printf("cannot open the USB device: %s\n", usb_link_error());
        return 3;
    }
    printf("device: %s\n", usb_link_path());

    context = malloc(libspdm_get_context_size());
    if (context == NULL || LIBSPDM_STATUS_IS_ERROR(libspdm_init_context(context))) {
        printf("cannot create the SPDM context\n");
        return 3;
    }
    libspdm_register_device_io_func(context, device_send, device_receive);
    libspdm_register_transport_layer_func(context, m_max_message, header_size, tail_size,
                                          m_use_tags ? tag_transport_encode : transport_encode,
                                          m_use_tags ? tag_transport_decode : transport_decode);
    libspdm_register_device_buffer_func(context, m_transfer_size + m_overhead,
                                        m_transfer_size + m_overhead, acquire_sender_buffer,
                                        release_buffer, acquire_receiver_buffer, release_buffer);
    scratch_size = libspdm_get_sizeof_required_scratch_buffer(context);
    scratch = malloc(scratch_size);
    if (scratch == NULL) {
        printf("out of memory\n");
        return 3;
    }
    libspdm_set_scratch_buffer(context, scratch, scratch_size);

    spdm_responder_conformance_test(context, suite_config);

    usb_link_close();
    free(scratch);
    free(context);

    if (!read_totals(&pass, &fail, &not_tested)) {
        printf("no totals in " TEST_LOG "\n");
        return 3;
    }
    printf("%u assertions passed, %u failed, %u test cases not tested, %u round trips over USB; "
           "details in " TEST_LOG "\n",
           pass, fail, not_tested, m_round_trips);
    if (pass == 0 && fail == 0) {
        printf("nothing was checked: the device did not answer the tests with SPDM\n");
        return 1;
    }
    return fail == 0 ? 0 : 1;
}
