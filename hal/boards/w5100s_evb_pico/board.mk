# WIZnet W5100S-EVB-Pico and Raspberry Pi Pico (RP2040) on the wolfHAL
# drivers. Used with TARGET=rp2040 WOLFHAL=1 BOARD=w5100s_evb_pico; arch.mk
# keeps the Cortex-M0+ flags and link address, hal/rp2040.ld the layout.
# wolfBoot uses the flash, UART0, the user LED and the watchdog tick (the
# watchdog itself only with RP2040_BOOT_GUARD=1); the W5100S is not touched.

CFLAGS+=-DWHAL_CFG_RP2040_FLASH_DIRECT_API_MAPPING
CFLAGS+=-DWHAL_CFG_RP2040_GPIO_DIRECT_API_MAPPING
CFLAGS+=-DWHAL_CFG_RP2040_WATCHDOG_DIRECT_API_MAPPING
# RP2040_RAM_LOG puts a board driver in front of the PL011 to copy the
# console into SRAM4, so the UART goes through the whal_Uart dispatch.
ifneq ($(RP2040_RAM_LOG),1)
  CFLAGS+=-DWHAL_CFG_PL011_UART_DIRECT_API_MAPPING
endif

# Console: send '\n' as "\r\n" (hal/wolfhal.c).
CFLAGS+=-DWOLFHAL_UART_CRLF

WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/reg.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/flash/rp2040_flash.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/gpio/rp2040_gpio.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/uart/pl011_uart.o
ifeq ($(RP2040_RAM_LOG),1)
  WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/uart/uart.o
endif
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/watchdog/rp2040_watchdog.o

OBJS+=$(WOLFHAL_OBJS)
APP_OBJS+=$(WOLFHAL_OBJS)

# Second-stage boot at the start of flash (wolfBoot only, not the app).
OBJS+=$(BOARD_DIR)/boot2.o
