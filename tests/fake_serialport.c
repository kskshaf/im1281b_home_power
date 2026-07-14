#include "protocol.h"

#include <libserialport.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct sp_port {
    char *control_path;
};

static const char *last_error = "fake serial error";

static int read_mode(const struct sp_port *port, char *mode, size_t size)
{
    FILE *file = fopen(port->control_path, "r");

    if (file == NULL || fgets(mode, (int)size, file) == NULL) {
        if (file != NULL) {
            fclose(file);
        }
        last_error = "control file unavailable";
        return -1;
    }
    fclose(file);
    mode[strcspn(mode, "\r\n")] = '\0';
    return 0;
}

static int is_disconnected(const struct sp_port *port)
{
    char mode[32];

    return read_mode(port, mode, sizeof(mode)) != 0 ||
           strcmp(mode, "disconnected") == 0;
}

enum sp_return sp_get_port_by_name(const char *name, struct sp_port **port_ptr)
{
    struct sp_port *port;

    if (name == NULL || port_ptr == NULL) {
        return SP_ERR_ARG;
    }
    port = calloc(1, sizeof(*port));
    if (port == NULL) {
        return SP_ERR_MEM;
    }
    port->control_path = strdup(name);
    if (port->control_path == NULL) {
        free(port);
        return SP_ERR_MEM;
    }
    *port_ptr = port;
    return SP_OK;
}

void sp_free_port(struct sp_port *port)
{
    if (port != NULL) {
        free(port->control_path);
        free(port);
    }
}

enum sp_return sp_open(struct sp_port *port, enum sp_mode mode)
{
    (void)mode;
    if (port == NULL) {
        return SP_ERR_ARG;
    }
    if (is_disconnected(port)) {
        last_error = "device disconnected";
        return SP_ERR_FAIL;
    }
    return SP_OK;
}

enum sp_return sp_close(struct sp_port *port)
{
    return port == NULL ? SP_ERR_ARG : SP_OK;
}

#define OK_SETTER(name, type) \
    enum sp_return name(struct sp_port *port, type value) \
    { \
        (void)value; \
        return port == NULL ? SP_ERR_ARG : SP_OK; \
    }

OK_SETTER(sp_set_baudrate, int)
OK_SETTER(sp_set_bits, int)
OK_SETTER(sp_set_parity, enum sp_parity)
OK_SETTER(sp_set_stopbits, int)
OK_SETTER(sp_set_flowcontrol, enum sp_flowcontrol)

enum sp_return sp_flush(struct sp_port *port, enum sp_buffer buffers)
{
    (void)buffers;
    if (port == NULL) {
        return SP_ERR_ARG;
    }
    if (is_disconnected(port)) {
        last_error = "device disconnected";
        return SP_ERR_FAIL;
    }
    return SP_OK;
}

enum sp_return sp_blocking_write(struct sp_port *port, const void *buf,
                                 size_t count, unsigned int timeout_ms)
{
    (void)buf;
    (void)timeout_ms;
    if (port == NULL || is_disconnected(port)) {
        last_error = "device disconnected";
        return SP_ERR_FAIL;
    }
    return (enum sp_return)count;
}

static void put_u32_be(unsigned char *output, unsigned long value)
{
    output[0] = (unsigned char)(value >> 24);
    output[1] = (unsigned char)(value >> 16);
    output[2] = (unsigned char)(value >> 8);
    output[3] = (unsigned char)value;
}

enum sp_return sp_blocking_read_next(struct sp_port *port, void *buf,
                                     size_t count, unsigned int timeout_ms)
{
    unsigned char frame[IM1281B_MEASUREMENT_RESPONSE_SIZE] = {1, 3, 32};
    const unsigned long values[] = {
        2300000UL, 1234UL, 456700UL, 12345UL,
        950UL, 0UL, 3550UL, 5000UL
    };
    char mode[32];
    uint16_t crc;

    (void)timeout_ms;
    if (port == NULL || buf == NULL || count < sizeof(frame)) {
        return SP_ERR_ARG;
    }
    if (read_mode(port, mode, sizeof(mode)) != 0 ||
        strcmp(mode, "disconnected") == 0) {
        last_error = "device disconnected";
        return SP_ERR_FAIL;
    }
    if (strcmp(mode, "timeout") == 0) {
        return SP_OK;
    }
    for (size_t index = 0; index < sizeof(values) / sizeof(values[0]); index++) {
        put_u32_be(&frame[3 + index * 4], values[index]);
    }
    crc = im1281b_modbus_crc16(frame, sizeof(frame) - 2);
    frame[sizeof(frame) - 2] = (unsigned char)crc;
    frame[sizeof(frame) - 1] = (unsigned char)(crc >> 8);
    if (strcmp(mode, "bad_crc") == 0) {
        frame[sizeof(frame) - 1] ^= 0xffU;
    }
    memcpy(buf, frame, sizeof(frame));
    return (enum sp_return)sizeof(frame);
}

char *sp_last_error_message(void)
{
    return strdup(last_error);
}

void sp_free_error_message(char *message)
{
    free(message);
}
