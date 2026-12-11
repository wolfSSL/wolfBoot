# TS50x platform root of trust signing tool

V?=0
ifeq ($(V),0)
  Q=@
endif

WOLFBOOT_LIB_WOLFSSL?=../../lib/wolfssl
WOLFBOOT_LIB_WOLFSSL:=$(abspath $(WOLFBOOT_LIB_WOLFSSL))

CC      = gcc
CFLAGS  = -Wall -Wextra -Werror -O2
CFLAGS += -I. -DWOLFSSL_USER_SETTINGS -I$(WOLFBOOT_LIB_WOLFSSL)
CFLAGS += -MMD -MP
LDFLAGS =

ifeq ($(DEBUG),1)
  CFLAGS += -g -DDEBUG_WOLFSSL
endif

WOLFCRYPT_SRCS = asn.c coding.c ecc.c error.c hash.c logging.c memory.c \
	random.c sha256.c sha512.c sha3.c sp_int.c sp_c32.c sp_c64.c \
	wc_encrypt.c wc_lms.c wc_lms_impl.c wc_mldsa.c wc_port.c wolfmath.c

OBJS = ts50x_sign.o $(WOLFCRYPT_SRCS:.c=.o)

vpath %.c $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/

.PHONY: all clean test

all: ts50x_sign

ts50x_sign: $(OBJS)
	@echo "  LD      $@"
	$(Q)$(CC) -o $@ $^ $(LDFLAGS)

%.o: %.c
	@echo "  CC      $<"
	$(Q)$(CC) $(CFLAGS) -c -o $@ $<

test: ts50x_sign
	./test.sh

clean:
	rm -f ts50x_sign *.o *.d

-include $(OBJS:.o=.d)
