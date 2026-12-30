#include "replay.h"

static void rejected(void)
{
    sk_state s = {0};
    sk_transition t;
    unsigned char saved[sizeof t];
    memset(&t, 0x55, sizeof t);
    memcpy(saved, &t, sizeof t);
    CHECK(!sk_step_rules(NULL, 'a', SK_SIMPLE1, &t));
    CHECK(!sk_step_rules(&s, 'a', SK_FJWZ, NULL));
    CHECK(!sk_step_rules(&s, 'a', SK_SIMPLE1 | SK_SIMPLE2, &t));
    CHECK(!sk_step_rules(&s, 'a', 64, &t));
    CHECK(!sk_step_rules(&s, 0xd800, SK_NO_SPELL, &t));
    CHECK(!sk_step_rules(&s, 0x110000, SK_STRICT, &t));
    s.method = SK_VNI;
    CHECK(!sk_step_rules(&s, 'a', SK_SIMPLE1, &t));
    CHECK(!sk_step_rules(&s, 'a', SK_SIMPLE2, &t));
    s.raw_length = 33;
    CHECK(!sk_step_rules(&s, 'a', SK_NO_RESTORE, &t));
    CHECK(!memcmp(saved, &t, sizeof t));
}

/* Every short continuation. replay_rules checks each step, in particular
 * that Backspace takes back a restoring key even after raw was rebased. */
static void explore(const editor *e, const char *keys, uint8_t flags, unsigned depth, unsigned *seen)
{
    for (const char *p = keys; *p; ++p) {
        editor next = *e;
        replay_rules(&next, (uint8_t)*p, flags);
        if (e->state.literal == SK_RESTORED && !next.state.literal && next.used) ++seen[next.rebased];
        if (!e->state.literal && !(flags & SK_NO_RESTORE) &&
            next.state.literal == SK_PLAIN) ++seen[2];
        if (depth > 1) explore(&next, keys, flags, depth - 1, seen);
    }
}

int main(void)
{
    rejected();
    unsigned seen[3] = {0};
    const char keys[] = "aowwWWFJwzeeioufjsrdxzsfnmthpcao0123456789\b\033 ,";
    uint32_t seed = 124;
    unsigned cases = 0;
    for (unsigned mode = 0; mode < 4; ++mode) {
        for (uint8_t flags = 0; flags < 64; ++flags) {
            if ((flags & 3) == 3 || ((mode & 1) && (flags & 3))) continue;
            editor e = {0};
            CHECK(sk_init_options(&e.state, (uint8_t)(mode & 1), (uint8_t)(mode >> 1)));
            const char *cancel = e.state.method == SK_VNI ? "a11" : "ass";
            for (const char *p = cancel; *p; ++p) replay_rules(&e, (uint8_t)*p, flags);
            CHECK(e.state.literal == SK_CANCELLED && e.used == 2);
            sk_transition t = replay_rules(&e, 'e', flags);
            CHECK(t.action == SK_EDIT && !t.edit.erase_count && t.edit.insert_count == 1);
            CHECK(e.state.literal == SK_PLAIN && e.used == 3 && e.state.raw_length == 4);
            CHECK(e.screen[0] == 'a' && e.screen[1] == (uint8_t)cancel[1] && e.screen[2] == 'e');
            CHECK(replay_rules(&e, ' ', flags).action == SK_COMMIT);
            for (unsigned i = 0; i < 16384; ++i) {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                replay_rules(&e, (uint8_t)keys[seed % (sizeof keys - 1)], flags);
            }
            const int vni = e.state.method == SK_VNI;
            const char *starts[] = {"", vni ? "tuo7n\b" : "tuown\b", vni ? "xoong\b" : "xooong\b"};
            for (unsigned i = 0; i < 3; ++i) {
                CHECK(sk_init_options(&e.state, (uint8_t)(mode & 1), (uint8_t)(mode >> 1)));
                e.used = 0;
                for (const char *p = starts[i]; *p; ++p) replay_rules(&e, (uint8_t)*p, flags);
                explore(&e, vni ? "aodgq169\b" : "aodgqsw\b", flags, 4, seen);
            }
            ++cases;
        }
    }
    CHECK(cases == 128);
    CHECK(seen[0] && seen[1] && seen[2]); /* fresh, rebased and unfaithful history */
    printf("%u valid mode/style/policy combinations, %u transitions passed\n"
           "%u restorations undone, %u after rebasing, %u kept literal\n",
           cases, cases * 16384, seen[0], seen[1], seen[2]);
    return 0;
}
