NAME = SPEEDTST
DESCRIPTION = "SpeedTestCE"
COMPRESSED = NO
ARCHIVED = NO
BSSHEAP_LOW = 0xD072C6

CFLAGS = -Wall -Wextra -Oz -DUI_COMMANDS=2048 -DUI_OVERLAY_COMMANDS=512 -DUI_FOCUSABLES=8
LTO = NO
EXTRA_LDFLAGS += --no-warn-execstack
EXTRA_PRE_LDFLAGS += --no-warn-execstack

UI_THEME = dark
include vendor/ceui/ui.mk
include $(shell cedev-config --makefile)
