/* Copyright 2026 */
/* SPDX-License-Identifier: GPL-2.0-or-later */

MEMORY
{
    flash0 (rx) : org = 0x00000000, len = 0x9E00
    flash1 (rx) : org = 0x00009E00, len = 0x6000
    flash2 (rx) : org = 0x00100000, len = 0x1000
    flash3 (rx) : org = 0x00300000, len = 4
    flash4 (rx) : org = 0x00300004, len = 4
    flash5 (rx) : org = 0x00300008, len = 4
    flash6 (rx) : org = 0x0000FE00, len = 0x200
    flash7 (rx) : org = 0x00000000, len = 0
    ram0   (wx) : org = 0x20000000, len = 0x3000
    ram1   (wx) : org = 0x00000000, len = 0
    ram2   (wx) : org = 0x00000000, len = 0
    ram3   (wx) : org = 0x00000000, len = 0
    ram4   (wx) : org = 0x00000000, len = 0
    ram5   (wx) : org = 0x00000000, len = 0
    ram6   (wx) : org = 0x00000000, len = 0
    ram7   (wx) : org = 0x00000000, len = 0
}

REGION_ALIAS("VECTORS_FLASH", flash0);
REGION_ALIAS("VECTORS_FLASH_LMA", flash0);
REGION_ALIAS("XTORS_FLASH", flash0);
REGION_ALIAS("XTORS_FLASH_LMA", flash0);
REGION_ALIAS("TEXT_FLASH", flash0);
REGION_ALIAS("TEXT_FLASH_LMA", flash0);
REGION_ALIAS("RODATA_FLASH", flash0);
REGION_ALIAS("RODATA_FLASH_LMA", flash0);
REGION_ALIAS("VARIOUS_FLASH", flash0);
REGION_ALIAS("VARIOUS_FLASH_LMA", flash0);
REGION_ALIAS("RAM_INIT_FLASH_LMA", flash0);
REGION_ALIAS("MAIN_STACK_RAM", ram0);
REGION_ALIAS("PROCESS_STACK_RAM", ram0);
REGION_ALIAS("DATA_RAM", ram0);
REGION_ALIAS("DATA_RAM_LMA", flash0);
REGION_ALIAS("BSS_RAM", ram0);
REGION_ALIAS("HEAP_RAM", ram0);

INCLUDE rules.ld

SECTIONS
{
    .eeprom_reserve 0x00009E00 :
    {
        KEEP(*(.eeprom_reserve))
    } > flash1

    .firmware_build 0x0000FE00 :
    {
        KEEP(*(.firmware_build))
    } > flash6

    .firmware_product 0x0000FE1C :
    {
        KEEP(*(.firmware_product))
    } > flash6

    .ldrom_contract_marker 0x0000FE50 :
    {
        KEEP(*(.ldrom_contract_marker))
    } > flash6

    .ldrom_probe_params 0x0000FFE0 :
    {
        KEEP(*(.ldrom_probe_params))
    } > flash6

    .aprom_image_end 0x0000FFFC :
    {
        KEEP(*(.aprom_image_end))
    } > flash6
}

ASSERT(SIZEOF(.ldrom_contract_marker) == 4,
       "LDROM APROM-valid marker is missing")
ASSERT(SIZEOF(.firmware_build) == 28,
       "Witmod firmware build identity must occupy 28 bytes")
ASSERT(SIZEOF(.firmware_product) == 50,
       "Witmod firmware product identity must occupy 50 bytes")
ASSERT(SIZEOF(.ldrom_probe_params) == 4,
       "LDROM matrix-probe parameters are missing")
ASSERT(SIZEOF(.aprom_image_end) == 4,
       "APROM image must cover the full 64 KiB update range")
ASSERT(SIZEOF(.eeprom_reserve) == 0x6000,
       "EEPROM reserve must fill its complete APROM image range")
