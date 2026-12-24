#!/usr/bin/env bash
# Host harness for the in-camera NEF lens-name injection (extensions/plugins/lens_exif).
# Builds plugins/lens_exif/rewrite.c + sdk/core/nef_file.c on the host with every
# firmware call routed to stdio stubs, then for each NEF given:
#   - copies it to WORKDIR and patches the copy's Exif to look like a Viltrox lens;
#   - runs the camera rewrite code on the copy;
#   - checks with exiftool (-validate warnings, tag values, MakerNote tag count),
#     LibRaw (identical unpacked sensor data) and nx_find_note (pixel_shift/merge
#     MakerNote locator) that the file is still valid and the new tags read back;
#   - repeats with injected write/open failures (crash safety) and a second pass
#     (idempotence); a non-Viltrox file must stay byte-identical.
# Usage: run.sh WORKDIR NEF...   (nothing is written outside WORKDIR; copies are deleted)
set -euo pipefail
W="$1"; shift
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
E="$ROOT/extensions"
mkdir -p "$W/inc"
cp "$E/sdk/core/nef_file.c" "$W/"
cp "$E/sdk/storage/card_read.h" "$W/inc/"
python3 - "$W" <<'PY'
import sys
W=sys.argv[1]
def sub(p,a,b):
    s=open(p).read(); assert a in s,(p,a); open(p,'w').write(s.replace(a,b))
sub(W+'/inc/card_read.h','#define Z72_CARD_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))','#define Z72_CARD_CALL(a,r,...) ((r (*)(__VA_ARGS__))harness_call(a))')
sub(W+'/nef_file.c','#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))','#define CALL(a,r,...) ((r (*)(__VA_ARGS__))harness_call(a))')
PY
. "$HERE/../sanitizer_cc.sh"
"$CC" -O1 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -include "$HERE/harness.h" \
   -I"$W/inc" -I"$E/sdk/core" -I"$E/sdk/abi" -I"$E/plugins/lens_exif" \
   "$HERE/harness.c" "$W/nef_file.c" "$E/plugins/lens_exif/rewrite.c" -o "$W/harness"
LR=$(brew --prefix libraw 2>/dev/null || echo /opt/homebrew/opt/libraw)
cc -O2 -I"$LR/include" "$HERE/rawhash.c" -L"$LR/lib" -lraw -o "$W/rawhash"

fails=0
check() { if [ "$2" = "$3" ]; then echo "  ok   $1: $2"; else echo "  FAIL $1: got '$2' want '$3'"; fails=$((fails+1)); fi; }
tags() { exiftool -n -s3 -ExifIFD:LensMake -ExifIFD:LensModel -ExifIFD:LensInfo "$1" | paste -sd'|' -; }
warnings() { exiftool -validate -warning -a -s3 "$1" 2>&1 | sort | paste -sd';' -; }
mncount() { exiftool -a -MakerNotes:all -s "$1" | wc -l | tr -d ' '; }
pixels() { "$W/rawhash" "$1" | sed -E 's/ lensmake=.*//'; }
# Writable copy (the input may be read-only).
copy_nef() { rm -f "$2"; cp "$1" "$2"; chmod u+w "$2"; }

for NEF in "$@"; do
  name=$(basename "$NEF")
  echo "== $name"
  ref_pixels=$(pixels "$NEF")
  echo "  $ref_pixels"
  F="$W/work.NEF"

  # 1. Nikon lens: no-op, byte-identical.
  copy_nef "$NEF" "$F"; before=$(shasum "$F" | cut -d' ' -f1)
  check "nikkor result" "$("$W/harness" rewrite "$F" | cut -d' ' -f1)" "result=other"
  check "nikkor bytes unchanged" "$(shasum "$F" | cut -d' ' -f1)" "$before"

  # scenario: label, model, patch flags, expected tags after the rewrite
  run_case() {
    local label="$1" model="$2" flags="$3" want="$4" tail="${5:-0}"
    copy_nef "$NEF" "$F"
    python3 "$HERE/simulate_lens.py" "$F" "$model" $flags
    # Optional trailing bytes make the file size odd and exercise the alignment pad.
    if [ "$tail" -gt 0 ]; then head -c "$tail" /dev/zero >> "$F"; fi
    local warn0 mn0 size0; warn0=$(warnings "$F"); mn0=$(mncount "$F"); size0=$(stat -f %z "$F")
    local note0; note0=$("$W/harness" note "$F")
    check "$label result" "$("$W/harness" rewrite "$F" | cut -d' ' -f1)" "result=written"
    check "$label tags" "$(tags "$F")" "$want"
    check "$label exiftool warnings unchanged" "$(warnings "$F")" "$warn0"
    check "$label MakerNote tag count" "$(mncount "$F")" "$mn0"
    check "$label LibRaw pixels" "$(pixels "$F")" "$ref_pixels"
    echo "       LibRaw lens: $("$W/rawhash" "$F" | sed -E 's/.*(lensmake=)/\1/')"
    check "$label nx_find_note" "$("$W/harness" note "$F" | sed -E 's/ root=[0-9]+//')" "$(echo "$note0" | sed -E 's/ root=[0-9]+//')"
    echo "       grew by $(( $(stat -f %z "$F") - size0 )) bytes"
    local size1; size1=$(stat -f %z "$F")
    check "$label second pass" "$("$W/harness" rewrite "$F" | cut -d' ' -f1)" "result=current"
    check "$label second pass size" "$(stat -f %z "$F")" "$size1"
  }
  run_case "35 LAB" "Viltrox AF 35mm f/1.2 LAB Z" "--make-empty --spec 35/1,35/1,12/10,12/10" \
           "Viltrox|Viltrox AF 35mm f/1.2 LAB Z|35 35 1.2 1.2"
  run_case "35 old fw" "Viltrox AF 35mm f/1.2 Z" "--make-empty --spec-zero" \
           "Viltrox|Viltrox AF 35mm f/1.2 LAB Z|35 35 1.2 1.2"
  run_case "14 Air" "Viltrox AF 14mm f/4.0 Z" "--make-absent --spec-absent" \
           "Viltrox|Viltrox AF 14mm f/4.0 Z/FE|14 14 4 4"
  run_case "35 other spelling" "VILTROX AF 35mm F1.2 LAB Z" "--make-empty --spec 35/1,35/1,12/10,12/10" \
           "Viltrox|Viltrox AF 35mm f/1.2 LAB Z|35 35 1.2 1.2"
  run_case "14 Air, odd size" "Viltrox AF 14mm f/4.0 Z" "--make-empty --spec-zero" \
           "Viltrox|Viltrox AF 14mm f/4.0 Z/FE|14 14 4 4" 3

  # Another body (IFD0 Model "NIKON Z 6_2") with a Viltrox LensModel: not a Z 7II NEF, untouched.
  copy_nef "$NEF" "$F"
  python3 "$HERE/simulate_lens.py" "$F" "Viltrox AF 14mm f/4.0 Z" --make-absent --spec-absent
  python3 - "$F" <<'PY'
import sys
p=sys.argv[1]; b=bytearray(open(p,'rb').read(1<<20)); i=b.find(b'NIKON Z 7_2\0')
assert i>=0; b[i+8]=ord('6')
with open(p,'r+b') as f: f.write(b)
PY
  before=$(shasum "$F" | cut -d' ' -f1)
  check "other body result" "$("$W/harness" rewrite "$F" | cut -d' ' -f1)" "result=layout"
  check "other body bytes unchanged" "$(shasum "$F" | cut -d' ' -f1)" "$before"

  # Crash safety on the 14 mm case (two inserted entries).
  fault() {
    local label="$1" envset="$2" want_result="$3"
    copy_nef "$NEF" "$F"
    python3 "$HERE/simulate_lens.py" "$F" "Viltrox AF 14mm f/4.0 Z" --make-absent --spec-absent
    local before_tags warn0; before_tags=$(tags "$F"); warn0=$(warnings "$F")
    local result
    result=$(env $envset "$W/harness" rewrite "$F")
    check "$label result" "${result%% *}" "$want_result"
    if [ -n "${4:-}" ]; then check "$label writes" "${result##*writes=}" "$4"; fi
    check "$label original tags still read" "$(tags "$F")" "$before_tags"
    check "$label exiftool warnings unchanged" "$(warnings "$F")" "$warn0"
    check "$label LibRaw pixels" "$(pixels "$F")" "$ref_pixels"
    check "$label retry" "$("$W/harness" rewrite "$F" | cut -d' ' -f1)" "result=written"
    check "$label retry tags" "$(tags "$F")" "Viltrox|Viltrox AF 14mm f/4.0 Z/FE|14 14 4 4"
  }
  fault "torn append" "HARNESS_FAIL_WRITE=1" "result=append"
  fault "damaged appended value" "HARNESS_BAD_APPEND=1" "result=reopen" 1
  fault "power-off during reopen for append" "HARNESS_STOP_OPEN=2" "result=stopped" 0
  fault "power-off during reopen for commit" "HARNESS_STOP_OPEN=3" "result=stopped" 1
  fault "lost before repoint" "HARNESS_FAIL_OPEN=3" "result=reopen"
  fault "torn pointer write" "HARNESS_FAIL_WRITE=2" "result=commit"
  rm -f "$F"
done
echo "failures: $fails"
[ "$fails" = 0 ]
