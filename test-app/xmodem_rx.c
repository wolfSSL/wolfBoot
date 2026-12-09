/* xmodem_rx.c
 *
 * XMODEM-CRC receiver common code for test-apps.
 * Writes the received image to the update partition. Uses the target's
 * UART, LED and jiffies helpers. Included by app_s32k1xx.c and
 * app_mcxe31b.c, and by tools/unit-tests/unit-xmodem-rx.c, which mocks
 * those helpers and the flash.
 *
 * Copyright (C) 2026 wolfSSL Inc.
 *
 * This file is part of wolfBoot.
 *
 * wolfBoot is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * wolfBoot is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#define XSOH    0x01
#define XEOT    0x04
#define XACK    0x06
#define XNAK    0x15
#define XCAN    0x18
#define XCRC    'C'     /* Request CRC mode */

#define XMODEM_PAYLOAD_SIZE     128
#define XMODEM_PACKET_SIZE_CRC  (3 + XMODEM_PAYLOAD_SIZE + 2)  /* SOH + blk + ~blk + data + CRC16 */
#define XMODEM_TIMEOUT_MS       1000
/* Space in the update partition below its trailer sectors */
#define XMODEM_MAX_SIZE         (WOLFBOOT_PARTITION_SIZE - \
                                 (WOLFBOOT_TRAILER_SECTORS * WOLFBOOT_SECTOR_SIZE))

/* CRC-16-CCITT for XMODEM-CRC mode */
static uint16_t APP_RAMFUNCTION crc16_ccitt(const uint8_t* data, int len)
{
    uint16_t crc = 0;
    int i, j;
    for (i = 0; i < len; i++) {
        crc ^= ((uint16_t)data[i] << 8);
        for (j = 0; j < 8; j++) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

/* Raw byte transmit for XMODEM (declared in hal, runs from RAM) */
extern void uart_tx(uint8_t byte);

/* RAM-based memory copy for use during flash operations */
static void APP_RAMFUNCTION ram_memcpy(void *dst, const void *src, uint32_t len)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (len--) {
        *d++ = *s++;
    }
}

static void APP_RAMFUNCTION xmodem_cancel(void)
{
    int i;
    for (i = 0; i < 10; i++) {
        uart_tx(XCAN);
    }
}

/* XMODEM receive state - passed to RAM function */
typedef struct {
    uint32_t dst_offset;
    int result;
    /* Debug counters */
    uint32_t pkts_received;
    uint32_t pkts_crc_fail;
    uint32_t pkts_num_fail;
    uint32_t pkts_soh_fail;
    uint32_t timeouts;
} xmodem_state_t;

/* Core XMODEM-CRC receive loop - runs entirely from RAM during flash operations
 * Uses XMODEM-CRC mode (133-byte packets with 16-bit CRC)
 * Returns: 0 on success, -1 on error
 */
static int APP_RAMFUNCTION xmodem_receive_ram(xmodem_state_t *state)
{
    uint8_t xpkt[XMODEM_PACKET_SIZE_CRC];
    uint8_t payload[XMODEM_PAYLOAD_SIZE];
    uint8_t pkt_num = 0, pkt_num_expected = 0xFF;
    uint32_t t_size = 0;
    uint32_t img_size;
    uint32_t now;
    uint32_t i = 0;
    int transfer_started = 0;
    int eot_expected = 0;
    int dup;
    int ret = -1;

    state->dst_offset = 0;
    state->result = -1;
    state->pkts_received = 0;
    state->pkts_crc_fail = 0;
    state->pkts_num_fail = 0;
    state->pkts_soh_fail = 0;
    state->timeouts = 0;

    /* Send 'C' to request CRC mode (XMODEM-CRC) */
    uart_tx(XCRC);

    while (1) {
        now = jiffies;  /* Direct access to volatile - faster than function call */
        i = 0;

        /* Receive packet - uses interrupt-buffered RX to avoid FIFO overflow */
        while (i < XMODEM_PACKET_SIZE_CRC) {
            int r = uart_rx_isr(&xpkt[i], XMODEM_PACKET_SIZE_CRC - i);
            if (r > 0) {
                i += r;
                now = jiffies;
                if (i >= 1 && xpkt[0] == XEOT) {
                    break;  /* End of transmission */
                }
            } else if (jiffies > (now + XMODEM_TIMEOUT_MS)) {
                now = jiffies;
                state->timeouts++;
                if (i == 0) {
                    uart_tx(XCRC);  /* Request CRC mode again */
                }
                i = 0;
            }
        }

        /* Check for EOT: refused until the whole image is in flash */
        if (xpkt[0] == XEOT) {
            if (!eot_expected) {
                xmodem_cancel();
                ret = -1;
                break;
            }
            uart_tx(XACK);
            led_red_on();  /* Indicate transfer complete */
            ret = 0;
            break;
        }

        /* Validate SOH */
        if (xpkt[0] != XSOH) {
            state->pkts_soh_fail++;
            continue;
        }
        state->pkts_received++;

        /* Validate packet number */
        pkt_num = xpkt[1];
        if ((uint8_t)(~xpkt[2]) == pkt_num) {
            uint16_t recv_crc, calc_crc;

            dup = 0;
            if (!transfer_started) {
                pkt_num_expected = pkt_num;
                transfer_started = 1;
            } else if (state->dst_offset > 0U &&
                    pkt_num == (uint8_t)(pkt_num_expected - 1U)) {
                /* The last block again: the sender missed its ACK */
                dup = 1;
            } else if (pkt_num_expected != pkt_num) {
                uart_tx(XNAK);
                continue;
            }

            /* Toggle LED to show activity */
            if ((pkt_num & 0x0F) == 0) {
                led_red_on();
            } else if ((pkt_num & 0x0F) == 8) {
                led_red_off();
            }

            /* Validate CRC-16 - XMODEM-CRC uses CRC over DATA bytes only */
            recv_crc = ((uint16_t)xpkt[XMODEM_PACKET_SIZE_CRC - 2] << 8) |
                       xpkt[XMODEM_PACKET_SIZE_CRC - 1];
            calc_crc = crc16_ccitt(xpkt + 3, XMODEM_PAYLOAD_SIZE);

            if (recv_crc == calc_crc && dup) {
                /* Already written: only ACK it again */
                uart_tx(XACK);
            } else if (recv_crc == calc_crc) {
                /* A block past the end of the image, or one that would reach
                 * the trailer sectors of the update partition */
                if (eot_expected ||
                        state->dst_offset + XMODEM_PAYLOAD_SIZE > XMODEM_MAX_SIZE) {
                    xmodem_cancel();
                    ret = -1;
                    break;
                }
                /* The image size (header offset 4) must fit, checked before
                 * the first block is ACKed or written */
                if (state->dst_offset == 0U) {
                    ram_memcpy(&img_size, xpkt + 3 + 4, sizeof(img_size));
                    if (img_size > XMODEM_MAX_SIZE - IMAGE_HEADER_SIZE) {
                        xmodem_cancel();
                        ret = -1;
                        break;
                    }
                    t_size = img_size + IMAGE_HEADER_SIZE;
                }

                /* Copy payload using RAM-based memcpy */
                ram_memcpy(payload, xpkt + 3, XMODEM_PAYLOAD_SIZE);

                /* Send ACK first, then write to flash.
                 * This allows sender to prepare next packet while we write.
                 * Risk: if write fails, we've already ACKed - but that's rare.
                 */
                uart_tx(XACK);

                /* Write to flash */
                ret = hal_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + state->dst_offset,
                                      payload, XMODEM_PAYLOAD_SIZE);
                if (ret != 0) {
                    xmodem_cancel();
                    /* No printf here - we're in RAM */
                    break;
                }
                pkt_num_expected++;
                state->dst_offset += XMODEM_PAYLOAD_SIZE;

                if (state->dst_offset >= t_size) {
                    eot_expected = 1;
                }
            } else {
                state->pkts_crc_fail++;
                uart_tx(XNAK);
            }
        } else {
            state->pkts_num_fail++;
            uart_tx(XNAK);
        }
    }

    state->result = ret;
    return ret;
}
