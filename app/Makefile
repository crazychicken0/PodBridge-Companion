# PodBridge Companion (make -C app; tools/build.py does the same on any OS): queue song removals, tag edits and playlist changes for PodBridge
# (no network needed; NanoNET's client is linked only for its app heap helper)
NAME    := nsp_companion
KIND    := app
OUT     := $(CURDIR)/build
NANONET ?= $(abspath $(CURDIR)/../third_party/NanoNET)
COMMON  := $(abspath $(CURDIR)/../common)
SRCS    := $(CURDIR)/companion.c $(COMMON)/nsp_util.c $(COMMON)/nsp_file.c $(COMMON)/nsp_ui.c \
           $(COMMON)/pbc_data.c $(NANONET)/client/nanonet_client.c
DEFS     = -I$(NANONET)/include -I$(NANONET)/client -I$(COMMON) -I$(NANOAPPS)
include $(NANONET)/platform/mk/nano.mk
