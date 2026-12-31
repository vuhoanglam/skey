#!/bin/sh
# Separate entry points keep symbolic table lookups local to each proof.
set -eu
cd "$(dirname "$0")/.."
cbmc --version

check() {
    echo "Composition: $1"
    cbmc -Iinclude -Isrc verify/compose_cbmc.c ${3-} --function "$1" \
        --unwind "$2" --unwinding-assertions --drop-unused-functions --slice-formula \
        --bounds-check --pointer-check --signed-overflow-check \
        --unsigned-overflow-check --conversion-check \
        --div-by-zero-check --undefined-shift-check
}

# Without phonology.c every spelling verdict is arbitrary, so those proofs hold
# for any dictionary. Only the late hat needs the real one.
# Include the appended key and the loop exit (SK_LONGEST + 2).
check main 3
check check_nucleus 9
check check_shape 3
check check_horns 6
check check_transfer 4
check check_double_o 6
check check_late_hat 6 src/phonology.c
check check_foreign 7
check check_retone 5
check check_spelt 9
check check_tone_letter 9
check check_long 9
