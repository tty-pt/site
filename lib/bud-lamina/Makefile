_REPO_ROOT_DEFAULT != cd ../.. && pwd
REPO_ROOT ?= $(_REPO_ROOT_DEFAULT)

CC ?= cc
AR ?= ar
MPATH ?= $(REPO_ROOT)/external/libstele/mk
include $(REPO_ROOT)/external/libstele/mk/portable.mk

CFLAGS := -O2 -g -Wall -Wextra -Wpedantic
ALL_CFLAGS = $(CFLAGS) -DAXIL_WS_NATIVE -DAXIL_WS_TLS \
	-I. \
	-I$(REPO_ROOT)/external/axil/include \
	-I$(REPO_ROOT)/external/libstele/include

LIB_OBJS = axil_ws_native.o
LIB = libbud-lamina.a

.PHONY: all clean test

all: $(LIB)

$(LIB): $(LIB_OBJS)
	$(AR) rcs $@ $(LIB_OBJS)

.SUFFIXES: .c .o

.c.o:
	$(CC) $(ALL_CFLAGS) -MMD -MP -c -o $@ $<

-include $(LIB_OBJS:.o=.d) /dev/null

test_ws_native: test_ws_native.c axil_ws_native.o
	$(CC) $(ALL_CFLAGS) -o $@ test_ws_native.c axil_ws_native.o -lssl -lcrypto

test: test_ws_native
	./test_ws_native

clean:
	rm -f $(LIB_OBJS) $(LIB_OBJS:.o=.d) $(LIB) test_ws_native
