XBE_TITLE = control-c
GEN_XISO = $(XBE_TITLE).iso
SRCS = $(CURDIR)/main.c
NXDK_DIR ?= /opt/nxdk
# the console build's stack size (port/xbox/build/link-xbox.sh); the last -stack wins
LDFLAGS += -stack:0x80000

include $(NXDK_DIR)/Makefile
