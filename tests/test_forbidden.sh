#!/bin/sh
# The forbidden-file check must accept this repository and catch planted fakes.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
"$root/scripts/check_forbidden.sh" "$root"
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
git -C "$t" init -q
echo ok > "$t/fine.txt"; git -C "$t" add fine.txt
"$root/scripts/check_forbidden.sh" "$t"
must_fail() { if "$root/scripts/check_forbidden.sh" "$t" >/dev/null 2>&1; then echo "NOT CAUGHT: $1"; exit 1; fi; echo "caught: $1"; }
echo fake > "$t/test.rpx"; git -C "$t" add -f test.rpx; must_fail test.rpx; git -C "$t" rm -qf test.rpx
echo fake > "$t/keys.txt"; git -C "$t" add -f keys.txt; must_fail keys.txt; git -C "$t" rm -qf keys.txt
printf '\177ELF\001\002\001\312\376\000\000\000\000\000\000\000\376\001' > "$t/holiday.jpg"; git -C "$t" add -f holiday.jpg; must_fail "renamed RPX"
