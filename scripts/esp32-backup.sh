#!/usr/bin/env bash
#
# Backup and restore of the whole flash of an ESP32.
#
# The copy is byte for byte: bootloader, partition table, firmware, NVS and
# LittleFS. It therefore works with any firmware and partition scheme.
# The SD card and the eFuses are left out.

set -euo pipefail

# The flash is read in chunks: if the USB connection loses data, only the failed
# chunk is repeated, not the whole read.
readonly CHUNK_BYTES=$((2 * 1024 * 1024))
readonly MAX_ATTEMPTS=3
readonly PARTITION_TABLE_OFFSET=$((0x8000))
readonly BAUD="${ESPTOOL_BAUD:-460800}"

usage() {
  cat <<EOF
Usage:
  $(basename "$0") backup  [-p PORT] [-o FOLDER]
  $(basename "$0") restore [-p PORT] BACKUP_FOLDER

Options:
  -p PORT    serial port (detected if omitted)
  -o FOLDER  where to save the backups (default: ~/esp32-backups)

Environment variables:
  ESPTOOL       esptool executable to use (default: the one from PlatformIO)
  ESPTOOL_BAUD  serial speed (default: 460800)

If the board is not detected, it is probably in deep sleep. To put it in
download mode: hold BOOT, press and release RESET, release BOOT.
EOF
}

die() {
  echo "ERROR: $*" >&2
  exit 1
}

find_esptool() {
  local pio_home="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}"
  if [ -n "${ESPTOOL:-}" ]; then
    ESPTOOL_CMD=("$ESPTOOL")
  elif [ -f "$pio_home/packages/tool-esptoolpy/esptool.py" ] && [ -x "$pio_home/penv/bin/python" ]; then
    ESPTOOL_CMD=("$pio_home/penv/bin/python" "$pio_home/packages/tool-esptoolpy/esptool.py")
  elif command -v esptool.py >/dev/null; then
    ESPTOOL_CMD=(esptool.py)
  elif command -v esptool >/dev/null; then
    ESPTOOL_CMD=(esptool)
  else
    die "esptool not found. Install PlatformIO or run: pip install esptool"
  fi
}

find_port() {
  [ -z "$PORT" ] || return 0
  local candidates=() device
  for device in /dev/cu.usbmodem* /dev/cu.usbserial* /dev/cu.wchusbserial* /dev/cu.SLAB_USBtoUART* \
    /dev/ttyACM* /dev/ttyUSB*; do
    [ -e "$device" ] && candidates+=("$device")
  done
  case ${#candidates[@]} in
    0) die "no board detected. Connect it over USB; if it is in deep sleep hold BOOT, press RESET and release BOOT." ;;
    1) PORT="${candidates[0]}" ;;
    *) die "several ports found, choose one with -p: ${candidates[*]}" ;;
  esac
}

# esp_run FINAL_RESET COMMAND [ARGUMENTS...]
# With no_reset the chip stays in the bootloader; otherwise the firmware would
# restart between one command and the next and could enter deep sleep.
esp_run() {
  local after="$1"
  shift
  "${ESPTOOL_CMD[@]}" --port "$PORT" --baud "$BAUD" --after "$after" "$@"
}

# Sets CHIP, MAC, FLASH_SIZE and FLASH_BYTES by reading the connected board.
identify_board() {
  local output
  echo "Connecting to $PORT..."
  output=$(esp_run no_reset flash_id 2>&1) || {
    echo "$output" >&2
    die "cannot talk to the board. Close any serial monitor and retry in download mode (BOOT + RESET)."
  }
  # The wording differs between esptool 4 ("Chip is X") and 5 ("Chip type: X").
  CHIP=$(sed -nE 's/^Chip (is|type:) *([^ ]+).*/\2/p' <<<"$output" | head -n 1)
  MAC=$(sed -nE 's/^MAC: *([0-9a-fA-F:]+).*/\1/p' <<<"$output" | head -n 1)
  FLASH_SIZE=$(sed -nE 's/^Detected flash size: *([0-9]+MB).*/\1/p' <<<"$output" | head -n 1)
  if [ -z "$CHIP" ] || [ -z "$MAC" ] || [ -z "$FLASH_SIZE" ]; then
    echo "$output" >&2
    die "cannot recognise the chip, MAC or flash size."
  fi
  FLASH_BYTES=$((${FLASH_SIZE%MB} * 1024 * 1024))
  echo "Board: $CHIP, MAC $MAC, flash $FLASH_SIZE"
}

file_bytes() { wc -c <"$1" | tr -d ' '; }

file_sha256() {
  if command -v shasum >/dev/null; then
    shasum -a 256 "$1" | cut -d ' ' -f 1
  else
    sha256sum "$1" | cut -d ' ' -f 1
  fi
}

manifest_value() { sed -n "s/^$1=//p" "$2"; }

# read_chunk OFFSET LENGTH FILE
read_chunk() {
  local attempt
  for ((attempt = 1; attempt <= MAX_ATTEMPTS; attempt++)); do
    if esp_run no_reset read_flash "$1" "$2" "$3" >"$WORK_DIR/esptool.log" 2>&1 &&
      [ "$(file_bytes "$3")" -eq "$2" ]; then
      return 0
    fi
    echo "  read failed (attempt $attempt of $MAX_ATTEMPTS)"
    sleep 1
  done
  tail -n 5 "$WORK_DIR/esptool.log" >&2
  return 1
}

remove_incomplete_backup() {
  [ -z "${WORK_DIR:-}" ] || rm -rf "$WORK_DIR"
}

cmd_backup() {
  local dest image offset=0 length magic
  identify_board

  # The dump may contain WiFi passwords and keys: only the owner gets access.
  umask 077
  mkdir -p "$OUT_DIR"
  dest="$OUT_DIR/$(date +%Y%m%d-%H%M%S)_${CHIP}_$(tr -d ':' <<<"$MAC")"
  [ ! -e "$dest" ] || die "already exists: $dest"

  # Work happens in an .incomplete folder, renamed only after verification:
  # a folder without that suffix is always a valid backup.
  WORK_DIR="$dest.incomplete"
  mkdir "$WORK_DIR"
  trap remove_incomplete_backup EXIT
  trap 'exit 130' INT TERM
  image="$WORK_DIR/flash.bin"
  : >"$image"

  while [ "$offset" -lt "$FLASH_BYTES" ]; do
    length=$((FLASH_BYTES - offset))
    [ "$length" -le "$CHUNK_BYTES" ] || length=$CHUNK_BYTES
    printf 'Reading %d-%d MB of %s\n' $((offset / 1048576)) $(((offset + length) / 1048576)) "$FLASH_SIZE"
    read_chunk "$offset" "$length" "$WORK_DIR/chunk.bin" ||
      die "read stopped at offset $offset. Try another USB cable or a lower speed (ESPTOOL_BAUD=115200)."
    cat "$WORK_DIR/chunk.bin" >>"$image"
    offset=$((offset + length))
  done

  # Without the partition table signature the flash is empty or encrypted.
  magic=$(od -An -tx1 -j "$PARTITION_TABLE_OFFSET" -N 2 "$image" | tr -d ' \n')
  [ "$magic" = "aa50" ] ||
    die "partition table not found: the flash is empty or encrypted, the backup would not be usable."

  echo "Verifying the backup against the flash..."
  esp_run hard_reset verify_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 "$image" \
    >"$WORK_DIR/esptool.log" 2>&1 || {
    tail -n 5 "$WORK_DIR/esptool.log" >&2
    die "the backup does not match the flash."
  }

  cat >"$WORK_DIR/info.txt" <<EOF
created=$(date +%Y-%m-%dT%H:%M:%S%z)
chip=$CHIP
mac=$MAC
flash_size=$FLASH_SIZE
sha256=$(file_sha256 "$image")
EOF
  rm -f "$WORK_DIR/chunk.bin" "$WORK_DIR/esptool.log"
  mv "$WORK_DIR" "$dest"
  WORK_DIR=""

  echo
  echo "Backup completed and verified: $dest"
  echo "It contains the data of the board, credentials included: do not publish it."
  echo "If the board does not restart by itself, press RESET."
}

cmd_restore() {
  local source="$1" image info answer
  image="$source/flash.bin"
  info="$source/info.txt"
  [ -f "$image" ] && [ -f "$info" ] || die "$source is not a valid backup (flash.bin and info.txt are needed)."
  echo "Checking the backup..."
  [ "$(file_sha256 "$image")" = "$(manifest_value sha256 "$info")" ] ||
    die "flash.bin is damaged: its SHA-256 does not match the one in info.txt."

  identify_board
  [ "$CHIP" = "$(manifest_value chip "$info")" ] ||
    die "the backup is from a $(manifest_value chip "$info"), the connected board is a $CHIP."
  [ "$(file_bytes "$image")" -eq "$FLASH_BYTES" ] ||
    die "the backup is from a $(manifest_value flash_size "$info") flash, the board has $FLASH_SIZE."
  [ "$MAC" = "$(manifest_value mac "$info")" ] ||
    echo "WARNING: the backup comes from another board (MAC $(manifest_value mac "$info"))."

  echo
  echo "The whole flash of $MAC will be replaced with the backup made on $(manifest_value created "$info")."
  read -r -p "Type YES to continue: " answer || true
  [ "$answer" = "YES" ] || die "restore cancelled, the board was not modified. Press RESET to restart it."

  # With "keep" esptool writes the bootloader as it is, without adapting its header.
  # At the end it checks the MD5 of what it wrote by itself.
  esp_run hard_reset write_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 "$image" ||
    die "write failed. The board can always be recovered: put it in download mode (BOOT + RESET) and run the restore again."

  echo
  echo "Restore completed. If the board does not restart by itself, press RESET."
}

PORT=""
OUT_DIR="$HOME/esp32-backups"
WORK_DIR=""
COMMAND="${1:-}"
[ $# -eq 0 ] || shift

while getopts ":p:o:h" option; do
  case "$option" in
    p) PORT="$OPTARG" ;;
    o) OUT_DIR="$OPTARG" ;;
    h) usage && exit 0 ;;
    *) usage >&2 && exit 2 ;;
  esac
done
shift $((OPTIND - 1))

case "$COMMAND" in
  backup)
    [ $# -eq 0 ] || { usage >&2 && exit 2; }
    find_esptool
    find_port
    cmd_backup
    ;;
  restore)
    [ $# -eq 1 ] || { usage >&2 && exit 2; }
    find_esptool
    find_port
    cmd_restore "$1"
    ;;
  -h | --help | help) usage ;;
  *) usage >&2 && exit 2 ;;
esac
