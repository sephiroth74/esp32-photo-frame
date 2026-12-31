#!/usr/bin/env bash
#
# Backup e ripristino dell'intera flash di un ESP32.
#
# La copia è byte per byte: bootloader, tabella delle partizioni, firmware, NVS
# e LittleFS. Funziona quindi con qualsiasi firmware e schema di partizioni.
# Restano fuori la scheda SD e gli eFuse.

set -euo pipefail

# La flash viene letta a blocchi: se la connessione USB perde dati si ripete
# solo il blocco fallito, non l'intera lettura.
readonly CHUNK_BYTES=$((2 * 1024 * 1024))
readonly MAX_ATTEMPTS=3
readonly PARTITION_TABLE_OFFSET=$((0x8000))
readonly BAUD="${ESPTOOL_BAUD:-460800}"

usage() {
  cat <<EOF
Uso:
  $(basename "$0") backup  [-p PORTA] [-o CARTELLA]
  $(basename "$0") restore [-p PORTA] CARTELLA_DEL_BACKUP

Opzioni:
  -p PORTA     porta seriale (se omessa viene rilevata)
  -o CARTELLA  dove salvare i backup (default: ~/esp32-backups)

Variabili d'ambiente:
  ESPTOOL       eseguibile esptool da usare (default: quello di PlatformIO)
  ESPTOOL_BAUD  velocità della seriale (default: 460800)

Se la scheda non viene rilevata, probabilmente è in deep sleep. Per metterla in
modalità download: tieni premuto BOOT, premi e rilascia RESET, rilascia BOOT.
EOF
}

die() {
  echo "ERRORE: $*" >&2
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
    die "esptool non trovato. Installa PlatformIO oppure esegui: pip install esptool"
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
    0) die "nessuna scheda rilevata. Collegala via USB; se è in deep sleep tieni premuto BOOT, premi RESET e rilascia BOOT." ;;
    1) PORT="${candidates[0]}" ;;
    *) die "trovate più porte, scegline una con -p: ${candidates[*]}" ;;
  esac
}

# esp_run RESET_FINALE COMANDO [ARGOMENTI...]
# Con no_reset il chip resta nel bootloader, altrimenti tra un comando e l'altro
# il firmware ripartirebbe e potrebbe entrare in deep sleep.
esp_run() {
  local after="$1"
  shift
  "${ESPTOOL_CMD[@]}" --port "$PORT" --baud "$BAUD" --after "$after" "$@"
}

# Imposta CHIP, MAC, FLASH_SIZE e FLASH_BYTES leggendo la scheda collegata.
identify_board() {
  local output
  echo "Connessione a $PORT..."
  output=$(esp_run no_reset flash_id 2>&1) || {
    echo "$output" >&2
    die "impossibile comunicare con la scheda. Chiudi eventuali monitor seriali e riprova in modalità download (BOOT + RESET)."
  }
  # La dicitura cambia tra esptool 4 ("Chip is X") e 5 ("Chip type: X").
  CHIP=$(sed -nE 's/^Chip (is|type:) *([^ ]+).*/\2/p' <<<"$output" | head -n 1)
  MAC=$(sed -nE 's/^MAC: *([0-9a-fA-F:]+).*/\1/p' <<<"$output" | head -n 1)
  FLASH_SIZE=$(sed -nE 's/^Detected flash size: *([0-9]+MB).*/\1/p' <<<"$output" | head -n 1)
  if [ -z "$CHIP" ] || [ -z "$MAC" ] || [ -z "$FLASH_SIZE" ]; then
    echo "$output" >&2
    die "non riesco a riconoscere chip, MAC o dimensione della flash."
  fi
  FLASH_BYTES=$((${FLASH_SIZE%MB} * 1024 * 1024))
  echo "Scheda: $CHIP, MAC $MAC, flash $FLASH_SIZE"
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

# read_chunk OFFSET LUNGHEZZA FILE
read_chunk() {
  local attempt
  for ((attempt = 1; attempt <= MAX_ATTEMPTS; attempt++)); do
    if esp_run no_reset read_flash "$1" "$2" "$3" >"$WORK_DIR/esptool.log" 2>&1 &&
      [ "$(file_bytes "$3")" -eq "$2" ]; then
      return 0
    fi
    echo "  lettura fallita (tentativo $attempt di $MAX_ATTEMPTS)"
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

  # Il dump può contenere password WiFi e chiavi: accesso solo al proprietario.
  umask 077
  mkdir -p "$OUT_DIR"
  dest="$OUT_DIR/$(date +%Y%m%d-%H%M%S)_${CHIP}_$(tr -d ':' <<<"$MAC")"
  [ ! -e "$dest" ] || die "esiste già: $dest"

  # Si lavora in una cartella .incomplete, rinominata solo a verifica riuscita:
  # una cartella senza quel suffisso è sempre un backup valido.
  WORK_DIR="$dest.incomplete"
  mkdir "$WORK_DIR"
  trap remove_incomplete_backup EXIT
  trap 'exit 130' INT TERM
  image="$WORK_DIR/flash.bin"
  : >"$image"

  while [ "$offset" -lt "$FLASH_BYTES" ]; do
    length=$((FLASH_BYTES - offset))
    [ "$length" -le "$CHUNK_BYTES" ] || length=$CHUNK_BYTES
    printf 'Lettura %d-%d MB di %s\n' $((offset / 1048576)) $(((offset + length) / 1048576)) "$FLASH_SIZE"
    read_chunk "$offset" "$length" "$WORK_DIR/chunk.bin" ||
      die "lettura interrotta all'offset $offset. Prova un altro cavo USB o una velocità inferiore (ESPTOOL_BAUD=115200)."
    cat "$WORK_DIR/chunk.bin" >>"$image"
    offset=$((offset + length))
  done

  # Senza la firma della tabella delle partizioni la flash è vuota o cifrata.
  magic=$(od -An -tx1 -j "$PARTITION_TABLE_OFFSET" -N 2 "$image" | tr -d ' \n')
  [ "$magic" = "aa50" ] ||
    die "tabella delle partizioni non trovata: la flash è vuota o cifrata, il backup non sarebbe utilizzabile."

  echo "Verifica del backup rispetto alla flash..."
  esp_run hard_reset verify_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 "$image" \
    >"$WORK_DIR/esptool.log" 2>&1 || {
    tail -n 5 "$WORK_DIR/esptool.log" >&2
    die "il backup non corrisponde alla flash."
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
  echo "Backup completato e verificato: $dest"
  echo "Contiene i dati della scheda, credenziali comprese: non pubblicarlo."
  echo "Se la scheda non riparte da sola, premi RESET."
}

cmd_restore() {
  local source="$1" image info answer
  image="$source/flash.bin"
  info="$source/info.txt"
  [ -f "$image" ] && [ -f "$info" ] || die "$source non è un backup valido (servono flash.bin e info.txt)."
  echo "Controllo del backup..."
  [ "$(file_sha256 "$image")" = "$(manifest_value sha256 "$info")" ] ||
    die "flash.bin è danneggiato: lo SHA-256 non corrisponde a quello in info.txt."

  identify_board
  [ "$CHIP" = "$(manifest_value chip "$info")" ] ||
    die "il backup è di un $(manifest_value chip "$info"), la scheda collegata è un $CHIP."
  [ "$(file_bytes "$image")" -eq "$FLASH_BYTES" ] ||
    die "il backup è di una flash da $(manifest_value flash_size "$info"), la scheda ne ha una da $FLASH_SIZE."
  [ "$MAC" = "$(manifest_value mac "$info")" ] ||
    echo "ATTENZIONE: il backup viene da un'altra scheda (MAC $(manifest_value mac "$info"))."

  echo
  echo "Tutto il contenuto della flash di $MAC sarà sostituito con il backup del $(manifest_value created "$info")."
  read -r -p "Scrivi SI per continuare: " answer || true
  [ "$answer" = "SI" ] || die "ripristino annullato, la scheda non è stata modificata. Premi RESET per riavviarla."

  # Con "keep" esptool scrive il bootloader così com'è, senza adattarne l'header.
  # Al termine ricontrolla da solo l'MD5 di quanto ha scritto.
  esp_run hard_reset write_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 "$image" ||
    die "scrittura non riuscita. La scheda si può sempre recuperare: mettila in modalità download (BOOT + RESET) e rilancia il ripristino."

  echo
  echo "Ripristino completato. Se la scheda non riparte da sola, premi RESET."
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
