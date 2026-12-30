#!/bin/sh
# Run from any directory. A missing tool, solver timeout or unproved goal fails.
set -eu
cd "$(dirname "$0")/.."

run_cbmc() {
    cbmc -Iinclude -Isrc "$@" --unwind 33 --unwinding-assertions \
        --bounds-check --pointer-check --signed-overflow-check \
        --unsigned-overflow-check --conversion-check \
        --div-by-zero-check --undefined-shift-check --trace
}

check_cbmc() {
    cbmc --version
    case "$1" in
        session|rules)
            for entry in composing literal backspace; do
                echo "$1: $entry"
                run_cbmc "src/$1.c" "verify/${1}_cbmc.c" --function "$entry"
                [ "$1" = session ] ||
                    run_cbmc -DSKEY_CUSTOM_RULES verify/session_cbmc.c --function "$entry"
            done
            return ;;
    esac
    case "$1" in
        policy)
            # CBMC 6.11 rejects array : 0 in the two unrelated Swift getters.
            # Omit only those definitions; track and sk_host_step are verbatim.
            scratch=$(mktemp -d)
            trap 'rm -f "$scratch/policy.c"; rmdir "$scratch"' EXIT
            sed '/^const .*sk_macro_keys(/,/^}/d; /^const .*sk_macro_prefix(/,/^}/d' \
                src/policy.c > "$scratch/policy.c"
            set -- "$scratch/policy.c" verify/policy_cbmc.c ;;
        phonology|tones) set -- "verify/${1}_cbmc.c" ;;
        *) set -- "src/$1.c" "verify/${1}_cbmc.c" ;;
    esac
    run_cbmc "$@" --function main
}

check_lean() {
    lean --version
    lean -DwarningAsError=true verify/Edit.lean
    lean -DwarningAsError=true verify/Trie.lean
}

check_wp() {
    frama-c -version
    echo
    # WP can exit successfully even when its external prover timed out.
    report=$(mktemp)
    trap 'rm -f "$report"' EXIT
    if ! frama-c -cpp-extra-args='-Iinclude -Isrc' -machdep x86_64 \
            -wp -wp-fct sk_make_edit -wp-rte -wp-prover qed,z3 \
            -wp-timeout 15 src/edit.c > "$report" 2>&1; then
        cat "$report"
        return 1
    fi
    cat "$report"
    awk '/Proved goals:/ { if ($(NF-1) == "/" && $(NF-2) + 0 > 0 && $(NF-2) == $NF) done = 1 }
         END { exit !done }' "$report" || {
       echo "WP did not report a complete, nonempty proof." >&2
       return 1
    }
}

case "${1:-all}" in
  cbmc) check_cbmc edit ;;
  session) check_cbmc session ;;
  rules) check_cbmc rules ;;
  policy) check_cbmc policy ;;
  compose) ./verify/compose.sh ;;
  phonology) check_cbmc phonology ;;
  tones) check_cbmc tones ;;
  lean) check_lean ;;
  wp)   check_wp ;;
  wp-offline) python3 verify/wp_offline.py ;;
  all)
    for target in edit session rules policy phonology tones; do
        check_cbmc "$target"
    done
    ./verify/compose.sh
    check_lean
    python3 verify/wp_offline.py
    ;;
  *)    echo "usage: $0 {cbmc|session|rules|policy|compose|phonology|tones|lean|wp|wp-offline|all}" >&2; exit 2 ;;
esac
