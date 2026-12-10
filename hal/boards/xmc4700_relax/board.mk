ARCH_FLASH_OFFSET=0x0C000000
$(call LSCRIPT_IN_DEFAULT,hal/xmc4.ld)

CFLAGS+=-DWHAL_CFG_NO_TIMEOUT

# Upstream wolfHAL drivers from lib/wolfHAL/src/. wolfBoot's hal_flash_*
# contract is satisfied by hal/wolfhal.c calling whal_Flash_*. The flash
# driver keeps its erase/program routine in .ramfunc, which hal/xmc4.ld
# and test-app/ARM-xmc4.ld place in RAM.
CFLAGS+=-DWHAL_CFG_XMC4_FLASH_DIRECT_API_MAPPING
CFLAGS+=-DWHAL_CFG_XMC4_GPIO_DIRECT_API_MAPPING
CFLAGS+=-DWHAL_CFG_XMC4_UART_DIRECT_API_MAPPING
CFLAGS+=-DWHAL_CFG_XMC4_UART_SINGLE_INSTANCE

WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/reg.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/flash/xmc4_flash.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/gpio/xmc4_gpio.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/uart/xmc4_uart.o

OBJS+=$(WOLFHAL_OBJS)
APP_OBJS+=$(WOLFHAL_OBJS)

# A bootloader self-update erases the flash that wolfBoot runs from, so the
# whole flash driver and the memset it calls (string.o) must be in RAM.
ifeq ($(RAM_CODE),1)
  WOLFHAL_FLASH_EXCLUDE_TEXT=*(EXCLUDE_FILE(*xmc4_flash.o *string.o) .text*)
  WOLFHAL_FLASH_EXCLUDE_RODATA=*(EXCLUDE_FILE(*xmc4_flash.o *string.o) .rodata*)
  WOLFHAL_FLASH_RAM_SECTIONS=*xmc4_flash.o(.text* .rodata*) *string.o(.text* .rodata*)
endif
