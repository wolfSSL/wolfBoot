# ROHM EVK_BD71805MWV (NXP i.MX 6SoloLite) on the wolfHAL drivers.
# Used with TARGET=imx6sl WOLFHAL=1 BOARD=imx6sl_bd71805: the console is
# the wolfHAL i.MX UART driver, the rest of the HAL stays in hal/imx6sl.c.

OBJS+=hal/imx6sl.o

# Bind the i.MX UART driver directly to whal_Uart_*.
CFLAGS+=-DWHAL_CFG_IMX_UART_DIRECT_API_MAPPING

# Console: send '\n' as "\r\n" (hal/wolfhal.c).
CFLAGS+=-DWOLFHAL_UART_CRLF

WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/reg.o
WOLFHAL_OBJS+=$(WOLFHAL_ROOT)/src/uart/imx_uart.o

OBJS+=$(WOLFHAL_OBJS)
