#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "${OUT}"' EXIT
for mode in listen-only normal; do
    FLAGS=(-DCONFIG_DASHKIT_BOARD_CAR_LIGHT_SYNC=1)
    if [[ "$mode" == listen-only ]]; then FLAGS+=(-DCONFIG_DASHKIT_CAN_LISTEN_ONLY=1); fi
    cc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-variable -g \
        -fsanitize=address,undefined -fno-sanitize-recover=all -pthread \
        "${FLAGS[@]}" -I "$ROOT/tools/test/twai_shim" -I "$ROOT/tools/test/shim" \
        -I "$ROOT/main/can" -I "$ROOT/main" \
        "$ROOT/main/can/native_twai.c" "$ROOT/tools/test/test_native_twai.c" \
        -o "$OUT/test-$mode"
    "$OUT/test-$mode"
    cc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-variable -g \
        -fsanitize=address,undefined -fno-sanitize-recover=all -pthread \
        "${FLAGS[@]}" -I "$ROOT/tools/test/twai_shim" -I "$ROOT/tools/test/shim" \
        -I "$ROOT/main/can" -I "$ROOT/main/can/dbc" -I "$ROOT/main/automation" \
        -I "$ROOT/main/controls" -I "$ROOT/main" \
        "$ROOT/main/can/can_manager.c" "$ROOT/tools/test/test_can_manager.c" \
        -o "$OUT/test-manager-$mode"
    "$OUT/test-manager-$mode"
done
