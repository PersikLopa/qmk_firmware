MCU_FAMILY = NUMICRO
MCU_SERIES = M251

MCU = cortex-m23
ARMV = 8
CHIBIOS_PORT = ARMv8-M-BL
MCU_STARTUP = M251
MCU_LDSCRIPT = kd87a_m252sd2ae
BOARD = KD87A

BOOTLOADER = custom
CUSTOM_MATRIX = lite
DEBOUNCE_TYPE = custom
RAW_ENABLE = yes

SRC += bootloader.c
SRC += debounce.c
SRC += platforms/chibios/drivers/witmod_m252_scan_rgb.c

EXTRAINCDIRS += $(CHIBIOS)/os/rt/templates

OPT_DEFS += -DM252SD2AE

LTO_ENABLE = yes
