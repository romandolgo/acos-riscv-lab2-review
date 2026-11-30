#!/usr/bin/env bash
set -euo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    exit 1
}

expect_error() {
    if "$work/emulator.out" "$@" >"$work/stats" 2>"$work/error"; then
        fail "expected an error for $*"
    fi
    [[ ! -s "$work/stats" && -s "$work/error" ]] || fail 'invalid error output'
}

"${CXX:-g++}" -std=c++23 -O2 -Wall -Wextra -Wpedantic -Werror \
    "$root"/*.cpp -o "$work/emulator.out"
cp -- "$root/task.bin" "$work/input.bin"

"$work/emulator.out" -t "$work/trace" -o "$work/dump" 0x0 100 -i "$work/input.bin" \
    >"$work/stats"
expected_lru='LRU|90.1163%|90.9091%|87.5000%|132|120|40|35'
expected_plru='bpLRU|89.5349%|90.9091%|85.0000%|132|120|40|34'
actual="$(awk -F'|' 'NR > 2 {
    for (i = 2; i < NF; ++i) {
        gsub(/[[:space:]]/, "", $i)
        printf "%s%s", $i, i == NF - 1 ? ORS : "|"
    }
}' "$work/stats")"
[[ "$actual" == "$expected_lru"$'\n'"$expected_plru" ]] || fail 'cache statistics'
[[ "$(wc -l <"$work/trace")" -eq 132 ]] || fail 'trace length'
[[ "$(awk 'END {print $1, $2, $3}' "$work/trace")" == '2194: 00100073 ebreak' ]] \
    || fail 'ebreak trace'
[[ "$(wc -c <"$work/dump")" -eq 236 ]] || fail 'dump length'
expected_dump='94 21 00 00 00 00 00 00 64 00 00 00 01 80 ff 80 ff 00 03 00 00 00 00 80'
actual_dump="$(
    {
        od -An -tx1 -N4 "$work/dump"
        od -An -tx1 -j128 -N20 "$work/dump"
    } | xargs
)"
[[ "$actual_dump" == "$expected_dump" ]] || fail 'dump PC, fragment header, or stored bytes'
printf 'PASS: task.bin statistics, trace and dump\n'

cp -- "$work/input.bin" "$work/ecall.bin"
printf '\x01\x00\x00\x00' | dd of="$work/ecall.bin" bs=1 seek=124 conv=notrunc status=none
"$work/emulator.out" -i "$work/ecall.bin" -t "$work/trace" >"$work/stats"
[[ "$(awk 'END {print $1, $2, $3}' "$work/trace")" == '2198: 00000073 ecall' ]] \
    || fail 'ecall trace'
printf 'PASS: alternate ecall path\n'

ln -s input.bin "$work/symlink.bin"
ln "$work/input.bin" "$work/hardlink.bin"
for path in "$work/input.bin" "$work/symlink.bin" "$work/hardlink.bin"; do
    expect_error -i "$work/input.bin" -t "$path"
    cmp -s -- "$root/task.bin" "$work/input.bin" || fail 'trace overwrote the input'
    expect_error -i "$work/input.bin" -o "$path" 0 4
    cmp -s -- "$root/task.bin" "$work/input.bin" || fail 'dump overwrote the input'
done
printf 'PASS: input protected through paths and links\n'

printf '\x20' >"$work/broken.bin"
expect_error -i "$work/broken.bin" -o "$work/new-dump" 0 4
[[ ! -e "$work/new-dump" ]] || fail 'invalid input left a dump'
expect_error -i "$work/input.bin" -o "$work/new-dump" 0 4 -t "$work/missing/trace"
[[ ! -e "$work/new-dump" ]] || fail 'failed trace left a new dump'
if [[ -c /dev/full ]]; then
    cp -- "$work/dump" "$work/original-dump"
    expect_error -i "$work/input.bin" -o "$work/dump" 0 4 -t /dev/full
    cmp -s -- "$work/dump" "$work/original-dump" || fail 'failed trace changed the old dump'
fi
if compgen -G "$work/.riscv-output-*" >/dev/null; then
    fail 'temporary output left behind'
fi
printf 'PASS: invalid input and output failures leave no unfinished files\n'
