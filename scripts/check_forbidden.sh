#!/bin/sh
# Fails if a game, key or Nintendo file is tracked or staged in git.
# Looks at names AND at the first bytes, so a renamed file is caught too.
# Usage: scripts/check_forbidden.sh [repository folder]
cd "${1:-$(dirname "$0")/..}" || exit 2
list=$(mktemp) || exit 2
trap 'rm -f "$list"' EXIT
git ls-files -z --cached --others --exclude-standard > "$list" || exit 2
xargs -0 -r python3 -I -c '
import sys, re, os
names = re.compile(r"(\.(rpx|rpl|wud|wux|wua|wuhb|tmd|tik|h3|app|keys|szs|sarc|bfres|bflim|gtx|gsh|gfd|bfsha|sharcfb|bfstm|bfwav|bfsar|rocsu|dmp|jks|keystore|p12)|(^|/)(keys\.txt|title\.cert|fw\.img|otp\.bin|seeprom\.bin|slc\.bin|mlc\.bin))$", re.I)
magics = [b"WUX0", b"WUP-", b"Yaz0", b"SARC", b"FRES", b"Gfx2", b"FSHA", b"FSTM", b"FWAV", b"FSAR", b"ROCSUBIN"]
bad = []
for f in sys.argv[1:]:
    if names.search(f): bad.append((f, "file name")); continue
    if not os.path.isfile(f) or os.path.islink(f): continue
    with open(f, "rb") as h: head = h.read(64)
    if head[:4] == b"\x7fELF" and (head[7:9] == b"\xca\xfe" or head[16:18] == b"\xfe\x01"): bad.append((f, "is a Wii U program"))
    elif any(head.startswith(m) for m in magics): bad.append((f, "is a game or game-made file"))
for f, why in bad: print("FORBIDDEN:", f, "(" + why + ")")
sys.exit(1 if bad else 0)
' < "$list" || { echo "Remove these files before committing."; exit 1; }
echo "No forbidden files."
