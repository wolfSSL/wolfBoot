#!/bin/bash

# Automatically sets required option bytes on STM32 boards based on .config

if ! which STM32_Programmer_CLI > /dev/null 2>&1; then
    echo "Error: please make sure STM32_Programmer_CLI is installed and in your PATH." >&2
    exit 1
fi

if [ ! -f .config ]; then
    echo "Error: .config file not found. Copy a file from config/examples into .config." >&2
    exit 1
fi


TARGET="$(awk -F '[?]=|:=|=' '$1 == "TARGET" { print $2 }' .config)"
if [ -z "$TARGET" -o \( "$TARGET" != "stm32h5" -a "$TARGET" != "stm32l5" -a "$TARGET" != "stm32u5" \) ]; then
    echo "Error: target found in .config: '$TARGET'." >&2
    echo "This script only supports the targets stm32h5, stm32l5 and stm32u5." >&2
    exit 1
fi

TZEN="$(awk -F '[?]=|:=|=' '$1 == "TZEN" { print $2 }' .config)"
if [ -z "$TZEN" -o "$TZEN" != 1 ]; then
    echo "Error: this script requires a .config with TZEN=1" >&2
    exit 1
fi

FLASH_OFFSET=0x08000000

WOLFBOOT_PARTITION_BOOT_ADDRESS="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_PARTITION_BOOT_ADDRESS" { print $2 }' .config)"
WOLFBOOT_PARTITION_SIZE="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_PARTITION_SIZE" { print $2 }' .config)"
WOLFBOOT_SECTOR_SIZE="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_SECTOR_SIZE" { print $2 }' .config)"
DUALBANK_SWAP="$(awk -F '[?]=|:=|=' '$1 == "DUALBANK_SWAP" { print $2 }' .config)"

last_wolfboot_sector=$(((WOLFBOOT_PARTITION_BOOT_ADDRESS - FLASH_OFFSET - 1) / WOLFBOOT_SECTOR_SIZE))
last_wolfboot_sector_hex="$(printf "0x%x" "$last_wolfboot_sector")"

last_partition_sector=$((last_wolfboot_sector + WOLFBOOT_PARTITION_SIZE / WOLFBOOT_SECTOR_SIZE))
last_partition_sector_hex="$(printf "0x%x" "$last_partition_sector")"

# Non-secure application data outside the partitions (WOLFBOOT_NS_DATA_ADDRESS
# and _SIZE). On STM32H5 the bank 2 watermark covers the whole bank, so it
# stops at the sector before the data area, which must start on a sector
# boundary above the update and swap partitions and end inside bank 2. On
# STM32L5 and STM32U5 bank 2 is non-secure already.
WOLFBOOT_NS_DATA_ADDRESS="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_NS_DATA_ADDRESS" { print $2 }' .config)"
WOLFBOOT_NS_DATA_SIZE="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_NS_DATA_SIZE" { print $2 }' .config)"
if [ "$TARGET" = stm32h5 ] && [ -n "$WOLFBOOT_NS_DATA_ADDRESS" ]; then
    WOLFBOOT_PARTITION_UPDATE_ADDRESS="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_PARTITION_UPDATE_ADDRESS" { print $2 }' .config)"
    WOLFBOOT_PARTITION_SWAP_ADDRESS="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_PARTITION_SWAP_ADDRESS" { print $2 }' .config)"
    WOLFBOOT_PARTITION_UPDATE_SIZE="$(awk -F '[?]=|:=|=' '$1 == "WOLFBOOT_PARTITION_UPDATE_SIZE" { print $2 }' .config)"
    FLASH_BANK2_OFFSET=0x08100000
    FLASH_END=0x08200000
    ns_alias=0x04000000
    ns_data=$((WOLFBOOT_NS_DATA_ADDRESS & ~ns_alias))
    ns_end=$((ns_data + ${WOLFBOOT_NS_DATA_SIZE:-0}))
    update_end=$(((WOLFBOOT_PARTITION_UPDATE_ADDRESS & ~ns_alias) + ${WOLFBOOT_PARTITION_UPDATE_SIZE:-$WOLFBOOT_PARTITION_SIZE}))
    swap_end=$(((WOLFBOOT_PARTITION_SWAP_ADDRESS & ~ns_alias) + WOLFBOOT_SECTOR_SIZE))
    if [ "$ns_end" -le "$ns_data" ] || [ "$ns_data" -lt $((FLASH_BANK2_OFFSET)) ] || \
       [ "$ns_end" -gt $((FLASH_END)) ]; then
        echo "Error: WOLFBOOT_NS_DATA_ADDRESS and _SIZE must describe an area inside flash bank 2" >&2
        exit 1
    fi
    if [ $(((ns_data - FLASH_BANK2_OFFSET) % WOLFBOOT_SECTOR_SIZE)) -ne 0 ]; then
        echo "Error: WOLFBOOT_NS_DATA_ADDRESS must start on a flash sector boundary" >&2
        exit 1
    fi
    if [ "$ns_data" -lt "$update_end" ] || [ "$ns_data" -lt "$swap_end" ]; then
        echo "Error: WOLFBOOT_NS_DATA_ADDRESS must be above the update and swap partitions" >&2
        exit 1
    fi
    # bank 2 stays secure up to the sector before the data area
    last_partition_sector=$(((ns_data - FLASH_BANK2_OFFSET) / WOLFBOOT_SECTOR_SIZE - 1))
    last_partition_sector_hex="$(printf "0x%x" "$last_partition_sector")"
fi

declare -a obn # option bytes names
declare -a obv # option bytes values
oblen=0        # length of the above arrays

# add option bytes entry
function add_ob() {
    obn[$oblen]="$1"
    obv[$oblen]="$2"
    ((oblen++))
}

add_ob TZEN      0xB4
add_ob SWAP_BANK 0x0

if [ "$TARGET" = stm32h5 ]; then
    add_ob SECBOOTADD  0xC0000
    add_ob SECWM1_STRT 0x0
    add_ob SECWM1_END  $last_wolfboot_sector_hex
    add_ob SECWM2_STRT 0x0
    add_ob SECWM2_END  $last_partition_sector_hex
elif [ "$TARGET" = stm32u5 ]; then
    add_ob nSWBOOT0     0x0
    add_ob nBOOT0       0x1
    add_ob SECBOOTADD0  0xC0000
    add_ob SECWM1_PSTRT 0x0
    add_ob SECWM1_PEND  $last_wolfboot_sector_hex
    if [ "$DUALBANK_SWAP" = 1 ]; then
        # The bank 2 copy of wolfBoot is secure too, so it can boot swapped
        add_ob SECWM2_PSTRT 0x0
        add_ob SECWM2_PEND  $last_wolfboot_sector_hex
    else
        add_ob SECWM2_PSTRT 0x7f
        add_ob SECWM2_PEND  0x0
    fi
elif [ "$TARGET" = stm32l5 ]; then
    add_ob DBANK        0x1
    add_ob nSWBOOT0     0x0
    add_ob nBOOT0       0x1
    add_ob SECBOOTADD0  0x180000
    add_ob SECWM1_PSTRT 0x0
    add_ob SECWM1_PEND  $last_wolfboot_sector_hex
    add_ob SECWM2_PSTRT 0x7f
    add_ob SECWM2_PEND  0x0
fi

echo "Setting the following option bytes:"

oblist=""

for ((i = 0; i < oblen; i++)); do
    echo -e "\t${obn[$i]}" = "${obv[$i]}"
    oblist="$oblist ${obn[$i]}=${obv[$i]}"
done

echo -n "Confirm? [Y/n] "
read confirm
confirm="${confirm,,}"

[ -n "$confirm" -a "$confirm" != "y" ] && exit 0

echo Setting option bytes...

STM32_Programmer_CLI -c port=swd -ob $oblist
ret=$?

if [ $ret -eq 0 ]; then
    echo "Option bytes set successfully."
else
    echo "Failed setting option bytes."
fi

exit $ret
