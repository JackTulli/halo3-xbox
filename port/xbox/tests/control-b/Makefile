XBE_TITLE = control-b
GEN_XISO = $(XBE_TITLE).iso
SRCS = $(CURDIR)/main.c
NXDK_DIR ?= /opt/nxdk
# the game's own objects, ahead of nxdk's libraries as in its link (port/xbox/build/link-xbox.sh)
HALO3_BUILD ?= /src/build-xbox
# (-nodefaultlib as there: the objects name msvcrt.lib, which CMake's Windows flags ask for)
LDFLAGS += -force:multiple -nodefaultlib \
	$(HALO3_BUILD)/CMakeFiles/halo3_xbox.dir/src/port/xbox/src/nx_string.c.obj \
	$(HALO3_BUILD)/CMakeFiles/halo3_runtime.dir/src/port/sdk/runtime/crt_divide.c.obj

include $(NXDK_DIR)/Makefile
