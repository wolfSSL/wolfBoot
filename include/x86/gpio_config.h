/**
 * @file gpio_config.h
 *
 */

#ifndef GPIO_CONFIG_H
#define GPIO_CONFIG_H

#include <stdint.h>

#define GPIO_COMM_4_PORT_ID 0x6a
#define GPIO_COMM_0_PORT_ID (0x6e)
#define GPIO_COMM_1_PORT_ID (0x6d)
#define GPIO_COMM_5_PORT_ID (0x69)
#define GPIO_MODE_NATIVE_1 0x01
#define GPIO_MODE_GPIO (0x0)
#define GPIO_RESET_PLTRST 0x02
#define GPIO_RESET_HOSTDEEPRESET (0x01)
#define GPIO_DIR_INPUT (0x1)
#define GPIO_DIR_OUTPUT (0x2)
#define GPIO_INTERRUPT_DISABLE (0x0)
#define GPIO_INTERRUPT_SCI (1 << 2)
#define GPIO_TERM_NONE (0x0)
#define GPIO_RXEVCONF_LEVEL (0)
#define GPIO_MODE_SHIFT 10
#define GPIO_MODE_MASK (0x7) << GPIO_MODE_SHIFT
#define GPIO_RESET_SHIFT 30
#define GPIO_RESET_MASK ((0x3U) << GPIO_RESET_SHIFT)
#define GPIO_DIR_SHIFT (0x8)
#define GPIO_DIR_MASK (0x3) << GPIO_DIR_SHIFT
#define GPIO_RXINV_SHIFT (23)
#define GPIO_RXINV_MASK (0x1) << 23
#define GPIO_INTERRUPT_SHIFT (17)
#define GPIO_INTERRUPT_MASK (0xf) << GPIO_INTERRUPT_SHIFT
#define GPIO_TERM_SHIFT (10)
#define GPIO_TERM_MASK (0xf) << GPIO_TERM_SHIFT
#define GPIO_RXEVCONF_SHIFT (25)
#define GPIO_RXEVCONF_MASK (0x3) << GPIO_RXEVCONF_SHIFT

#define GPIO_GPPC_B9_CFG_OFF (0x790)
#define GPIO_GPPC_B10_CFG_OFF (0x7a0)
#define GPIO_GPPC_B15_CFG_OFF (0x7f0)
#define GPIO_GPPC_B16_CFG_OFF (0x800)
#define GPIO_GPPC_B17_CFG_OFF (0x810)
#define GPIO_GPPC_B18_CFG_OFF (0x820)
#define GPIO_GPPC_C6_CFG_OFF (0x760)
#define GPIO_GPPC_C7_CFG_OFF (0x770)
#define GPIO_GPPC_C8_CFG_OFF (0x780)
#define GPIO_GPPC_C9_CFG_OFF (0x790)
#define GPIO_GPPC_C10_CFG_OFF (0x7a0)
#define GPIO_GPPC_C11_CFG_OFF (0x7b0)
#define GPIO_GPPC_C12_CFG_OFF (0x7c0)
#define GPIO_GPPC_C13_CFG_OFF (0x7d0)
#define GPIO_GPPC_C14_CFG_OFF (0x7e0)
#define GPIO_GPPC_C15_CFG_OFF (0x7f0)
#define GPIO_GPPC_C16_CFG_OFF (0x800)
#define GPIO_GPPC_C17_CFG_OFF (0x810)
#define GPIO_GPPC_C20_CFG_OFF (0x840)
#define GPIO_GPPC_C21_CFG_OFF (0x850)
#define GPIO_GPPC_C22_CFG_OFF (0x860)
#define GPIO_GPPC_D0_CFG_OFF (0x900)
#define GPIO_GPPC_D1_CFG_OFF (0x910)
#define GPIO_GPPC_D2_CFG_OFF (0x920)
#define GPIO_GPP_R0_CFG_OFF (0x700)
#define GPIO_GPP_R1_CFG_OFF (0x710)
#define GPIO_GPP_R2_CFG_OFF (0x720)
#define GPIO_GPP_R3_CFG_OFF (0x730)
#define GPIO_GPP_R4_CFG_OFF (0x740)
#define GPIO_GPP_R5_CFG_OFF (0x750)
#define GPIO_GPPC_A8_CFG_OFF (0xa20)
#define GPIO_GPPC_E12_CFG_OFF (0xb30)
#define GPIO_GPPC_E15_CFG_OFF (0xb60)
#define GPIO_GPPC_E16_CFG_OFF (0xb70)
#define GPIO_GPPC_E19_CFG_OFF (0xba0)
#define GPIO_GPPC_E21_CFG_OFF (0xbc0)
#define GPIO_GPPC_E22_CFG_OFF (0xbd0)
#define GPIO_GPPC_F9_CFG_OFF (0x910)
#define GPIO_GPPC_A9_CFG_OFF (0xa30)
#define GPIO_GPPC_T2_CFG_OFF (0x8c0)
#define GPIO_GPPC_T3_CFG_OFF (0x8d0)
#define GPIO_GPPC_A0_CFG_OFF (0x9a0)
#define GPIO_GPPC_B12_CFG_OFF (0x7c0)
#define GPIO_GPPC_B21_CFG_OFF (0x850)
#define GPIO_GPPC_B22_CFG_OFF (0x860)
#define GPIO_GPPC_C23_CFG_OFF (0x870)
#define GPIO_GPPC_S0_CFG_OFF (0x700)
#define GPIO_GPPC_S1_CFG_OFF (0x710)
#define GPIO_GPPC_S2_CFG_OFF (0x720)
#define GPIO_GPPC_S3_CFG_OFF (0x730)
#define GPIO_GPPC_S4_CFG_OFF (0x740)
#define GPIO_GPPC_S5_CFG_OFF (0x750)
#define GPIO_GPPC_S6_CFG_OFF (0x760)
#define GPIO_GPPC_S7_CFG_OFF (0x770)
#define GPIO_GPPC_H6_CFG_OFF (0x7e0)
#define GPIO_GPPC_H7_CFG_OFF (0x7f0)
#define GPIO_GPPC_H8_CFG_OFF (0x800)
#define GPIO_GPPC_H9_CFG_OFF (0x810)

#define GPIO_OWN_MASK (0x3)
/* struct tgl_gpio, enum gpio_config_flags and struct tgl_gpio_conf are defined
 * by the includer (src/x86/tgl_fsp.c); only the pad tables live here. */

#if defined (TARGET_kontron_vx3060_s2) || defined (TARGET_nai_68int6)

#ifdef WOLFBOOT_TGL_PCH_H
/* Tiger Lake PCH-H. Pad offsets are 0x600 + 16 * the pad's index in its
 * community. */
#define GPIO_COMM_3_PORT_ID (0x6b)
#define GPIO_RESET_RSMRST (0x0)
#define GPIO_PCH_H_A4_CFG_OFF (0x6c0)
#define GPIO_PCH_H_A8_CFG_OFF (0x700)
#define GPIO_PCH_H_A9_CFG_OFF (0x710)
#define GPIO_PCH_H_R0_CFG_OFF (0x790)
#define GPIO_PCH_H_R1_CFG_OFF (0x7a0)
#define GPIO_PCH_H_R2_CFG_OFF (0x7b0)
#define GPIO_PCH_H_R3_CFG_OFF (0x7c0)
#define GPIO_PCH_H_R4_CFG_OFF (0x7d0)
#define GPIO_PCH_H_R5_CFG_OFF (0x7e0)
#define GPIO_PCH_H_B9_CFG_OFF (0x960)
#define GPIO_PCH_H_B10_CFG_OFF (0x970)
#define GPIO_PCH_H_B15_CFG_OFF (0x9c0)
#define GPIO_PCH_H_B16_CFG_OFF (0x9d0)
#define GPIO_PCH_H_B17_CFG_OFF (0x9e0)
#define GPIO_PCH_H_B18_CFG_OFF (0x9f0)
#define GPIO_PCH_H_D0_CFG_OFF (0x600)
#define GPIO_PCH_H_D1_CFG_OFF (0x610)
#define GPIO_PCH_H_C6_CFG_OFF (0x800)
#define GPIO_PCH_H_C7_CFG_OFF (0x810)
#define GPIO_PCH_H_C8_CFG_OFF (0x820)
#define GPIO_PCH_H_C9_CFG_OFF (0x830)
#define GPIO_PCH_H_C10_CFG_OFF (0x840)
#define GPIO_PCH_H_C11_CFG_OFF (0x850)
#define GPIO_PCH_H_C12_CFG_OFF (0x860)
#define GPIO_PCH_H_C13_CFG_OFF (0x870)
#define GPIO_PCH_H_C14_CFG_OFF (0x880)
#define GPIO_PCH_H_C15_CFG_OFF (0x890)
#define GPIO_PCH_H_C16_CFG_OFF (0x8a0)
#define GPIO_PCH_H_C17_CFG_OFF (0x8b0)
#define GPIO_PCH_H_C20_CFG_OFF (0x8e0)
#define GPIO_PCH_H_C21_CFG_OFF (0x8f0)
#define GPIO_PCH_H_C22_CFG_OFF (0x900)
#define GPIO_PCH_H_E12_CFG_OFF (0x6c0)
#define GPIO_PCH_H_F9_CFG_OFF (0x760)
#define GPIO_PCH_H_H6_CFG_OFF (0x660)
#define GPIO_PCH_H_H7_CFG_OFF (0x670)
#define GPIO_PCH_H_H8_CFG_OFF (0x680)
#define GPIO_PCH_H_H9_CFG_OFF (0x690)
#define GPIO_PCH_H_A0_CFG_OFF (0x680)
#define GPIO_PCH_H_A11_CFG_OFF (0x730)
#define GPIO_PCH_H_A12_CFG_OFF (0x740)
#define GPIO_PCH_H_A13_CFG_OFF (0x750)
#define GPIO_PCH_H_B12_CFG_OFF (0x990)
#define GPIO_PCH_H_B14_CFG_OFF (0x9b0)
#define GPIO_PCH_H_B22_CFG_OFF (0xa30)
#define GPIO_PCH_H_B23_CFG_OFF (0xa40)
#define GPIO_PCH_H_D11_CFG_OFF (0x6b0)
#define GPIO_PCH_H_D12_CFG_OFF (0x6c0)
#define GPIO_PCH_H_C5_CFG_OFF (0x7f0)
#define GPIO_PCH_H_G1_CFG_OFF (0x9b0)
#define GPIO_PCH_H_G2_CFG_OFF (0x9c0)
#define GPIO_PCH_H_G3_CFG_OFF (0x9d0)
#define GPIO_PCH_H_G4_CFG_OFF (0x9e0)
#define GPIO_PCH_H_G6_CFG_OFF (0xa00)
#define GPIO_PCH_H_G7_CFG_OFF (0xa10)
#define GPIO_PCH_H_E0_CFG_OFF (0x600)
#define GPIO_PCH_H_E6_CFG_OFF (0x660)
#define GPIO_PCH_H_F3_CFG_OFF (0x700)
#define GPIO_PCH_H_F4_CFG_OFF (0x710)
#define GPIO_PCH_H_F7_CFG_OFF (0x740)
#define GPIO_PCH_H_F12_CFG_OFF (0x790)
#define GPIO_PCH_H_F13_CFG_OFF (0x7a0)
#define GPIO_PCH_H_F16_CFG_OFF (0x7d0)
#define GPIO_PCH_H_F18_CFG_OFF (0x7f0)
#define GPIO_PCH_H_F23_CFG_OFF (0x840)
#define GPIO_PCH_H_H10_CFG_OFF (0x6a0)
#define GPIO_PCH_H_H12_CFG_OFF (0x6c0)
#define GPIO_PCH_H_H13_CFG_OFF (0x6d0)
#define GPIO_PCH_H_H14_CFG_OFF (0x6e0)
#define GPIO_PCH_H_H17_CFG_OFF (0x710)
#define GPIO_PCH_H_H18_CFG_OFF (0x720)
#define GPIO_PCH_H_H23_CFG_OFF (0x770)
#define GPIO_PCH_H_J0_CFG_OFF (0x780)
#define GPIO_PCH_H_J8_CFG_OFF (0x800)
#define GPIO_PCH_H_J9_CFG_OFF (0x810)
#define GPIO_PCH_H_K0_CFG_OFF (0x820)
#define GPIO_PCH_H_K3_CFG_OFF (0x850)
#define GPIO_PCH_H_K4_CFG_OFF (0x860)
#define GPIO_PCH_H_I1_CFG_OFF (0x610)
#define GPIO_PCH_H_I2_CFG_OFF (0x620)
#define GPIO_PCH_H_I4_CFG_OFF (0x640)
#endif /* WOLFBOOT_TGL_PCH_H */

#if defined (TARGET_nai_68int6) && defined (WOLFBOOT_NAI_68INT6H)
/* 68INT6H pad settings, snapshotted from a running board with the stock
 * BIOS; HOSTSW_OWN and PADCFGLOCK are not captured. */
/* Console UART2 pads (C20/C21), muxed before anything prints. */
static const struct tgl_gpio_conf gpio_table_tempram[] = {
    /* PAD C20 UART2_RXD (DW0=0x44000702 DW1=0x00000033) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C20_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C21 UART2_TXD (DW0=0x44000700 DW1=0x00000034) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C21_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
};

/* No PCIe switch, so nothing to strap before memory init. */
static const struct tgl_gpio_conf gpio_table_premem[] = {
};

static const struct tgl_gpio_conf gpio_table_presilicon[] = {
    /* PAD C8 UART0_RXD (DW0=0x44000702 DW1=0x00000023) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C9 UART0_TXD (DW0=0x44000700 DW1=0x00000024) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C10 UART0_RTSB (DW0=0x44000300 DW1=0x00000025) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C11 UART0_CTSB (DW0=0x44000300 DW1=0x00000026) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C11_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C12 UART1_RXD (DW0=0x80100502 DW1=0x00003027) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = 0x0C,
     .gpio_interrupt = 0x08,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x00,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C13 UART1_TXD (DW0=0x84000601 DW1=0x00000028) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C13_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C14 UART1_RTSB (DW0=0x84000201 DW1=0x00000029) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C14_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C15 UART1_CTSB (DW0=0x84000201 DW1=0x0000002A) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C15_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A8 ESPI_CS2B (DW0=0x44000300 DW1=0x00000026) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD E12 USB2_OCB_3 (DW0=0x44000300 DW1=0x00000069) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_E12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD F9 SATA_DEVSLP_7 (DW0=0x00880102 DW1=0x00003073) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = 0x0C,
     .gpio_interrupt = 0x04,
     .gpio_rxinv = 0x01,
     .gpio_rxevconf = 0x00,
     .gpio_reset = GPIO_RESET_RSMRST},
    /* PAD A9 ESPI_CS3B (DW0=0x84000201 DW1=0x00000027) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C22 UART2_RTSB (DW0=0x42100102 DW1=0x00003035) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C22_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = 0x0C,
     .gpio_interrupt = 0x08,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x01,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B10 SRCCLKREQB_5 (DW0=0x44000300 DW1=0x0000004F) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B9 SRCCLKREQB_4 (DW0=0x44000300 DW1=0x0000004E) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C6 ISH_I2C2_SDA (DW0=0x44000300 DW1=0x00000021) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C7 ISH_I2C2_SCL (DW0=0x44000300 DW1=0x00000022) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD D1 SPI1_CLK (DW0=0x44000300 DW1=0x0000005E) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_D1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD D0 SPI1_CSB (DW0=0x82100102 DW1=0x0000005D) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_D0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x08,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x01,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD R0 HDA_BCLK (DW0=0x44000700 DW1=0x00000031) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_R0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R1 HDA_SYNC (DW0=0x44000700 DW1=0x00003C32) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_R1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R2 HDA_SDO (DW0=0x44000700 DW1=0x00003C33) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_R2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R3 HDA_SDI_0 (DW0=0x44000700 DW1=0x00003C34) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_R3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R4 HDA_RSTB (DW0=0x44000700 DW1=0x00000035) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_R4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R5 HDA_SDI_1 (DW0=0x44000300 DW1=0x00000036) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_R5_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B15 GSPI0_CS0B (DW0=0x84000700 DW1=0x00000054) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B15_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B16 GSPI0_CLK (DW0=0x84000700 DW1=0x00000055) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B16_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B17 GSPI0_MISO (DW0=0x84000702 DW1=0x00000056) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B17_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B18 GSPI0_MOSI (DW0=0x84000700 DW1=0x00000057) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B18_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C16 I2C0_SDA (DW0=0x84000702 DW1=0x0000002B) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C16_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C17 I2C0_SCL (DW0=0x84000702 DW1=0x00000030) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C17_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H6 SRCCLKREQB_12 (DW0=0x84000102 DW1=0x0000002A) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H7 SRCCLKREQB_13 (DW0=0x84000201 DW1=0x0000002B) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H8 SRCCLKREQB_14 (DW0=0x84000201 DW1=0x00000030) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H9 SRCCLKREQB_15 (DW0=0x84000201 DW1=0x00000031) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A0 ESPI_IO_0 (DW0=0x84000200 DW1=0x00000018) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A4 ESPI_CS0B (DW0=0x84000200 DW1=0x00000022): SSD write
     * protect, driven low. Floating, the SSD discards writes. */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A11 ESPI_ALERT1B (DW0=0x84000200 DW1=0x00000029) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A11_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A12 ESPI_ALERT2B (DW0=0x84000201 DW1=0x0000002a) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A13 ESPI_ALERT3B (DW0=0x84000200 DW1=0x0000002b) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_A13_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B12 SLP_S0B (DW0=0x84000201 DW1=0x00000051) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B14 SPKR (DW0=0x84000200 DW1=0x00000053) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B14_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B22 GSPI1_MOSI (DW0=0x44000200 DW1=0x0000005b) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B22_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B23 SML1ALERTB (DW0=0x44000201 DW1=0x0000005c) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_PCH_H_B23_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD D11 GPP_D_11 (DW0=0x84000201 DW1=0x00000068) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_D11_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD D12 ISH_UART0_CTSB (DW0=0x84000201 DW1=0x00000069) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_D12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C5 SML0ALERTB (DW0=0x44000200 DW1=0x00000020) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_C5_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD G1 DDPA_CTRLDATA (DW0=0x44000200 DW1=0x00000040) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_G1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD G2 DNX_FORCE_RELOAD (DW0=0x84000200 DW1=0x00000041) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_G2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD G3 GMII_MDC_0 (DW0=0x84000201 DW1=0x00000042) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_G3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD G4 GMII_MDIO_0 (DW0=0x84000201 DW1=0x00000043) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_G4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD G6 GPPC_G_6 (DW0=0x84000201 DW1=0x00000045) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_G6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD G7 GPPC_G_7 (DW0=0x84000201 DW1=0x00000046) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_PCH_H_G7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD E0 SATAXPCIE_0 (DW0=0x84000201 DW1=0x0000005d) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_E0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD E6 SATA_DEVSLP_2 (DW0=0x84000201 DW1=0x00000063) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_E6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F3 SATAXPCIE_6 (DW0=0x84000200 DW1=0x0000006d) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F4 SATAXPCIE_7 (DW0=0x84000201 DW1=0x0000006e) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F7 SATA_DEVSLP_5 (DW0=0x84000201 DW1=0x00000071) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F12 SATA_SDATAOUT1 (DW0=0x44000201 DW1=0x00000076) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD F13 SATA_SDATAOUT0 (DW0=0x84000201 DW1=0x00000077) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F13_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F16 M2_SKT2_CFG_1 (DW0=0x84000201 DW1=0x00000020) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F16_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F18 M2_SKT2_CFG_3 (DW0=0x84000201 DW1=0x00000022) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F18_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F23 GPP_F_23 (DW0=0x84000201 DW1=0x00000027) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_3_PORT_ID,
             .cfg_offset = GPIO_PCH_H_F23_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H10 SML2CLK (DW0=0x84000201 DW1=0x00000032) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H12 SML2ALERTB (DW0=0x84000201 DW1=0x00000034) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H13 SML3CLK (DW0=0x84000201 DW1=0x00000035) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H13_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H14 SML3DATA (DW0=0x84000200 DW1=0x00000036) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H14_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H17 SML4DATA (DW0=0x84000201 DW1=0x00000039) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H17_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H18 SML4ALERTB (DW0=0x84000200 DW1=0x0000003a) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H18_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H23 TIME_SYNC_0 (DW0=0x84000201 DW1=0x0000003f) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_H23_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD J0 CNV_PA_BLANKING (DW0=0x84000201 DW1=0x04000040) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_J0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD J8 GPP_J_8 (DW0=0x84000201 DW1=0x04000048) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_J8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD J9 GPP_J_9 (DW0=0x84000200 DW1=0x04000049) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_J9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD K0 GSXDOUT (DW0=0x84000201 DW1=0x0000004a) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_K0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD K3 GSXSRESETB (DW0=0x84000201 DW1=0x0000004d) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_K3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD K4 GSXCLK (DW0=0x84000201 DW1=0x0000004e) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_PCH_H_K4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD I1 DDSP_HPD_1 (DW0=0x84000200 DW1=0x00000057) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_PCH_H_I1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD I2 DDSP_HPD_2 (DW0=0x84000200 DW1=0x00000058) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_PCH_H_I2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD I4 DDSP_HPD_4 (DW0=0x84000200 DW1=0x0000005a) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_PCH_H_I4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
};

#elif defined (TARGET_nai_68int6)
/* PCIe switch lane configuration, strapped on GPP_B21/B22 (MUX_SEL1/0) and
 * GPP_S4/S7/S6 (BOOTCFG2/1/0); the BIOS default is 8x1 */
#if defined(NAI_68INT6_PCIE_LANES_1x4_4x1)
#define NAI_PCIE_STRAP_MUX_SEL1 1
#define NAI_PCIE_STRAP_MUX_SEL0 0
#define NAI_PCIE_STRAP_BOOTCFG2 0
#define NAI_PCIE_STRAP_BOOTCFG1 0
#define NAI_PCIE_STRAP_BOOTCFG0 1
#elif defined(NAI_68INT6_PCIE_LANES_4x1_1x4)
#define NAI_PCIE_STRAP_MUX_SEL1 0
#define NAI_PCIE_STRAP_MUX_SEL0 1
#define NAI_PCIE_STRAP_BOOTCFG2 0
#define NAI_PCIE_STRAP_BOOTCFG1 1
#define NAI_PCIE_STRAP_BOOTCFG0 0
#elif defined(NAI_68INT6_PCIE_LANES_1x4_1x4)
#define NAI_PCIE_STRAP_MUX_SEL1 0
#define NAI_PCIE_STRAP_MUX_SEL0 0
#define NAI_PCIE_STRAP_BOOTCFG2 0
#define NAI_PCIE_STRAP_BOOTCFG1 1
#define NAI_PCIE_STRAP_BOOTCFG0 1
#elif defined(NAI_68INT6_PCIE_LANES_1x8)
#define NAI_PCIE_STRAP_MUX_SEL1 0
#define NAI_PCIE_STRAP_MUX_SEL0 0
#define NAI_PCIE_STRAP_BOOTCFG2 1
#define NAI_PCIE_STRAP_BOOTCFG1 0
#define NAI_PCIE_STRAP_BOOTCFG0 0
#else /* 8x1 */
#define NAI_PCIE_STRAP_MUX_SEL1 1
#define NAI_PCIE_STRAP_MUX_SEL0 1
#define NAI_PCIE_STRAP_BOOTCFG2 0
#define NAI_PCIE_STRAP_BOOTCFG1 0
#define NAI_PCIE_STRAP_BOOTCFG0 0
#endif

/* PCIe switch non-transparent mode (GPP_S2) */
#ifndef NAI_68INT6_PCIE_NT
#define NAI_68INT6_PCIE_NT 0
#endif
#if NAI_68INT6_PCIE_NT != 0 && NAI_68INT6_PCIE_NT != 1
#error "NAI_68INT6_PCIE_NT must be 0 or 1"
#endif

/* Backplane PCIe reference clock (GPP_A0) */
#ifndef NAI_68INT6_BACKPLANE_CLK
#define NAI_68INT6_BACKPLANE_CLK 0
#endif
#if NAI_68INT6_BACKPLANE_CLK != 0 && NAI_68INT6_BACKPLANE_CLK != 1
#error "NAI_68INT6_BACKPLANE_CLK must be 0 or 1"
#endif

/* Pad settings snapshotted from a running 68INT6 with the stock BIOS.
 * HOSTSW_OWN and PADCFGLOCK are not captured. */

/* Console UART2 pads (C20/C21), muxed before anything prints. */
static const struct tgl_gpio_conf gpio_table_tempram[] = {
    /* PAD C20  (DW0=0x44000702 DW1=0x00020122) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C20_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C21  (DW0=0x44000700 DW1=0x00000123) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C21_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
};

/* PCIe switch and backplane straps, in the order the stock BIOS writes
 * them, before memory init. */
static const struct tgl_gpio_conf gpio_table_premem[] = {
    /* PAD S0: low */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S1: low */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S3: low */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S5: low */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S5_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S2: PCIe switch NT (low = transparent) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_68INT6_PCIE_NT,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B12: low until PCIE_RDY, then driven high */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B21: PCIe lane strap MUX_SEL1 */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B21_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_PCIE_STRAP_MUX_SEL1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B22: PCIe lane strap MUX_SEL0 */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B22_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_PCIE_STRAP_MUX_SEL0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S4: PCIe lane strap BOOTCFG2 */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_PCIE_STRAP_BOOTCFG2,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S7: PCIe lane strap BOOTCFG1 */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_PCIE_STRAP_BOOTCFG1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD S6: PCIe lane strap BOOTCFG0 */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_S6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_PCIE_STRAP_BOOTCFG0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A0: backplane PCIe clock (low = off) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_A0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = NAI_68INT6_BACKPLANE_CLK,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C23: PCIE_RDY input (high = ready) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C23_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
};

/* The rest of the stock pad settings, applied after silicon init. */
static const struct tgl_gpio_conf gpio_table_presilicon[] = {
    /* PAD C8  (DW0=0x44000702 DW1=0x00020176) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C9  (DW0=0x44000700 DW1=0x00000177) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C10  (DW0=0x44000300 DW1=0x00000018) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C11  (DW0=0x44000300 DW1=0x00000019) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C11_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C12  (DW0=0x44000702 DW1=0x0002011A) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C13  (DW0=0x44000700 DW1=0x0000011B) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C13_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C14  (DW0=0x40100102 DW1=0x0000301C) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C14_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = 0x0C,
     .gpio_interrupt = 0x08,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x00,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C15  (DW0=0x84000201 DW1=0x0000001D) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C15_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD E19  (DW0=0x44001600 DW1=0x00003C3F) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E19_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x05,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD A8  (DW0=0x44000B00 DW1=0x00000048) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_A8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x02,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD E12  (DW0=0x84000201 DW1=0x00000038) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD E15  (DW0=0x44000B00 DW1=0x0000003B) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E15_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x02,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD E16  (DW0=0x84000102 DW1=0x0000003C) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E16_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD F9  (DW0=0x84000201 DW1=0x0000005F) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_F9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD A9  (DW0=0x44000B00 DW1=0x00000049) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_A9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x02,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD E21  (DW0=0x44001600 DW1=0x00003C41) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E21_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x05,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD E22  (DW0=0x84000200 DW1=0x00000042) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E22_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD T2  (DW0=0x44000B00 DW1=0x00001032) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_T2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x02,
     .gpio_dir = 0x03,
     .gpio_term = 0x04,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD T3  (DW0=0x44000B00 DW1=0x00001033) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_T3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = 0x02,
     .gpio_dir = 0x03,
     .gpio_term = 0x04,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C22  (DW0=0x42100102 DW1=0x00003024) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C22_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = 0x0C,
     .gpio_interrupt = 0x08,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x01,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B10  (DW0=0x44000300 DW1=0x00000022) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B9  (DW0=0x44000300 DW1=0x00000021) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C6  (DW0=0x04000702 DW1=0x00000074) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = 0x00},
    /* PAD C7  (DW0=0x04000702 DW1=0x00000075) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = 0x00},
    /* PAD D1  (DW0=0x84000200 DW1=0x0000002D) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_D1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD D0  (DW0=0x82100102 DW1=0x0000002C) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_D0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x08,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x01,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD D2: held low; the OS drives it high for the IPMC */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_D2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD R0  (DW0=0x44000700 DW1=0x0003C058) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R0_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R1  (DW0=0x44000700 DW1=0x0003FC59) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R1_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R2  (DW0=0x44000600 DW1=0x0003FC5A) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R2_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R3  (DW0=0x44000700 DW1=0x0003FC5B) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R3_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = 0x0F,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R4  (DW0=0x44000700 DW1=0x0003C05C) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R4_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD R5  (DW0=0x84000200 DW1=0x0000005D) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R5_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* GSPI0 (B15-B18) and I2C0 (C16/C17) in native mode, as stock. */
    /* PAD B15  (DW0=0x44000601 DW1=0x00000027) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B15_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B16  (DW0=0x84000601 DW1=0x00000028) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B16_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD B17  (DW0=0x44000702 DW1=0x00010029) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B17_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD B18  (DW0=0x84000600 DW1=0x0000002A) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B18_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD C16  (DW0=0x44000702 DW1=0x0000001E) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C16_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD C17  (DW0=0x44000702 DW1=0x0000001F) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C17_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = 0x03,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET},
    /* PAD H6  (DW0=0x84000200 DW1=0x0000001A) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_H6_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 0,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H7  (DW0=0x84000201 DW1=0x0000001B) USB power enable */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_H7_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H8  (DW0=0x84000201 DW1=0x0000001C) USB power enable */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_H8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* PAD H9  (DW0=0x84000201 DW1=0x0000001D) USB power enable */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_H9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET |
          GPIO_SET_TERM | GPIO_SET_INTERRUPT | GPIO_SET_RXINV |
          GPIO_SET_RXEVCONF | GPIO_SET_TX),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_interrupt = 0x00,
     .gpio_rxinv = 0x00,
     .gpio_rxevconf = 0x02,
     .gpio_tx = 1,
     .gpio_reset = GPIO_RESET_PLTRST},
};

#else /* TARGET_kontron_vx3060_s2 */
static const struct tgl_gpio_conf gpio_table_tempram[] = {
    /* UART 0 */
    {.gpio =
         {
             /* PAD C8 */
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C8_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             /* PAD C9 */
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C9_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C11_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* UART - 1*/
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C12_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C13_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C14_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C15_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* UART - 2*/
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C20_CFG_OFF,
         },
     .flags =
         (GPIO_SET_DIRECTION | GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C21_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_term = GPIO_TERM_NONE,
     .gpio_reset = GPIO_RESET_PLTRST},
};

static const struct tgl_gpio_conf gpio_table_premem[] = {
};

static const struct tgl_gpio_conf gpio_table_presilicon[] = {
    /* Disable CNVi (Bluetooth Radio Interface) */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E19_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* set to GPIO mode as native functions aren't used */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_A8_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E12_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E15_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E16_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},

    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_F9_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    /* test points */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_A9_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E21_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_E22_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_OUTPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST},
     /* FUSA_DIAGTEST pads (T2/T3) are intentionally not programmed. */
    /* TPM */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C22_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_RXINV | GPIO_SET_RESET |
          GPIO_SET_RXEVCONF | GPIO_SET_TERM | GPIO_SET_INTERRUPT),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_rxinv = 1,
     .gpio_rxevconf = GPIO_RXEVCONF_LEVEL,
     .gpio_interrupt = GPIO_INTERRUPT_SCI,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET,
     .gpio_term = GPIO_TERM_NONE},
    /* PCH I2C5 */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B10_CFG_OFF,
         },
     .flags =
         (GPIO_SET_MODE | GPIO_SET_INTERRUPT | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_0_PORT_ID,
             .cfg_offset = GPIO_GPPC_B9_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    /* SMLINK1 to PD */
    {/* SM1 CLK */
     .gpio =
         {
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C6_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             /* SM1 DATA */
             .comm_port_id = GPIO_COMM_4_PORT_ID,
             .cfg_offset = GPIO_GPPC_C7_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_NATIVE_1,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    /* watchdog */
    {.gpio =
         {
             /* PLD_WDT_IRQ0 */
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_D1_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             /* PLD_WDT_IRQ1 */
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_D0_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET,
     .gpio_term = GPIO_TERM_NONE},
    /* wake from i225/E810/i210/M2_TOP/M2_BOT/XMC */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_1_PORT_ID,
             .cfg_offset = GPIO_GPPC_D2_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_HOSTDEEPRESET,
     .gpio_term = GPIO_TERM_NONE},
    /* Audio, disabled */
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R0_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R1_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R2_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R3_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R4_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},
    {.gpio =
         {
             .comm_port_id = GPIO_COMM_5_PORT_ID,
             .cfg_offset = GPIO_GPP_R5_CFG_OFF,
         },
     .flags = (GPIO_SET_MODE | GPIO_SET_DIRECTION | GPIO_SET_INTERRUPT |
               GPIO_SET_RESET | GPIO_SET_TERM),
     .gpio_mode = GPIO_MODE_GPIO,
     .gpio_dir = GPIO_DIR_INPUT,
     .gpio_interrupt = GPIO_INTERRUPT_DISABLE,
     .gpio_reset = GPIO_RESET_PLTRST,
     .gpio_term = GPIO_TERM_NONE},

};
#endif /* TARGET_nai_68int6 */

#endif /* TARGET_kontron_vx3060_s2 || TARGET_nai_68int6 */

#endif // GPIO_CONFIG_H
