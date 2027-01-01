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

enum { FREE = SK_NO_SPELL | SK_NO_RESTORE };

static editor typed(const char *keys, uint8_t flags, uint8_t modern)
{
    editor e = {0};
    CHECK(sk_init_options(&e.state, SK_TELEX, modern));
    while (*keys) replay_rules(&e, (uint8_t)*keys++, flags);
    return e;
}

static void shows(const editor *e, const char *text)
{
    CHECK(e->used == strlen(text));
    for (unsigned i = 0; i < e->used; ++i) CHECK(e->screen[i] == (uint8_t)text[i]);
}

/* A space ended the word and was deleted. */
static void continues(void)
{
    static const struct { const char *word, *yes, *no; } words[] = {
        {"vao", "fsrxjFS", "cntez12., "}, {"tie", "nmpuesf", "gklo1"}, {"vaof", "sz", "fc"},
        {"hello", "", "sfea"}, {"file", "", "sr"}, {"Nguyeenx", "s", "ThVAx"}, {"tooo", "nc", "l"}, {"", "", "as"},
    };
    for (unsigned mode = 0; mode < 2; ++mode) {
        const uint8_t flags = mode ? FREE : 0;
        for (unsigned i = 0; i < sizeof words / sizeof *words; ++i) {
            const editor e = typed(words[i].word, flags, 0);
            for (const char *k = words[i].yes; *k; ++k) CHECK(sk_continues(&e.state, (uint8_t)*k, flags) == 1);
            for (const char *k = words[i].no; *k; ++k) CHECK(sk_continues(&e.state, (uint8_t)*k, flags) == 0);
            CHECK(!sk_continues(&e.state, SK_BACKSPACE, flags) && !sk_continues(&e.state, SK_ESCAPE, flags));
        }
    }
    CHECK(!sk_continues(NULL, 's', 0));
}

/* Without restoration a tone key after a plain oo that has no c or ng yet is a
 * letter. replay_rules compares every step with the older reading. */
static void tone_letters(void)
{
    static const struct { const char *keys, *shown; } letters[] = {
        {"rooof", "roof"}, {"dooor", "door"}, {"mooons", "moons"}, {"chooose", "choose"},
        {"tooox", "toox"}, {"tooojs", "toojs"}, {"ROOOF", "ROOF"}, {"rOooF", "rOoF"},
        /* The rest of the word is letters too, wherever the first tone key is. */
        {"dooorstep", "doorstep"}, {"mooonstone", "moonstone"}, {"rooofing", "roofing"},
        {"fooolprooof", "foolproof"}, {"cooolest", "coolest"}, {"roookies", "rookies"},
        {"quooos", "quoos"}, {"xooosng", "xoosng"},
        /* The habit of pressing it again still gives one letter. */
        {"roooff", "roof"}, {"dooorr", "door"}, {"roooffs", "roofs"}, {"roooffing", "roofing"},
        {"roooffff", "roofff"}, {"ROOOFF", "ROOF"}, {"rooofF", "rooF"},
        /* z only ever took a tone back, so it is typed as often as pressed. */
        {"boooz", "booz"}, {"booozer", "boozer"}, {"booozz", "boozz"},
        /* Escape shows every key. Backspace leaves an open word. */
        {"rooof\033", "rooof"}, {"roooff\033", "roooff"}, {"dooorstep\033", "dooorstep"},
        {"rooof\033\b", "rooo"}, {"rooof\b", "roo"}, {"roooff\b", "roo"}, {"rooof\bs", "roos"},
    };
    /* c and ng still make it a vowel, also after a deletion. */
    static const struct { const char *keys; unsigned length; uint32_t vowel; } vowels[] = {
        {"cooocs", 4, 0xf3}, {"xooongs", 5, 0xf3}, {"gooongf", 5, 0xf2}, {"COOOCS", 4, 0xd3},
        {"rooof\bcs", 4, 0xf3}, {"roooff\bngj", 5, 0x1ecd}, {"cooocsf", 4, 0xf2},
    };
    static const uint8_t variants[] = {0, SK_SIMPLE1, SK_SIMPLE2, SK_FJWZ, SK_STRICT, SK_STRICT | SK_FJWZ};
    for (unsigned v = 0; v < 2 * sizeof variants; ++v) {
        const uint8_t flags = variants[v / 2] | FREE, modern = v & 1;
        for (unsigned i = 0; i < sizeof letters / sizeof *letters; ++i) {
            const editor e = typed(letters[i].keys, flags, modern);
            shows(&e, letters[i].shown);
        }
        for (unsigned i = 0; i < sizeof vowels / sizeof *vowels && !(flags & SK_STRICT); ++i) {
            const editor e = typed(vowels[i].keys, flags, modern);
            CHECK(e.used == vowels[i].length && e.screen[2] == vowels[i].vowel && !e.state.literal);
        }
        /* ng has closed the syllable, so the next one takes its own tone. */
        static const struct { const char *keys; unsigned length, at; uint32_t vowel; } joined[] = {
            {"XooongNooif", 8, 6, 0x1ed3}, {"XooongNoot\bif", 8, 6, 0x1ed3}, {"BooongTauf", 8, 6, 0xe0},
            {"XooongChaor", 9, 7, 0x1ea3}, {"XOOONGNOOIF", 8, 6, 0x1ed2},
        };
        for (unsigned i = 0; i < sizeof joined / sizeof *joined; ++i) {
            const editor e = typed(joined[i].keys, flags, modern);
            CHECK(e.used == joined[i].length && e.screen[joined[i].at] == joined[i].vowel);
        }
        /* A tone typed before the oo stays on it. */
        const editor early = typed("tosooo", flags, modern);
        CHECK(early.used == 4 && early.screen[1] == 0xf3 && early.screen[2] == 'o');
        /* A vowel that has a tone can still change it, or drop it. */
        if (!(flags & SK_STRICT)) {
            const editor change = typed("oooroof\bcsof", flags, modern);
            CHECK(change.used == 6 && change.screen[4] == 0x1ed3 && !change.state.literal);
            const editor drop = typed("oooroof\bcsofF", flags, modern);
            CHECK(drop.used == 7 && drop.screen[4] == 0xf4 && drop.screen[6] == 'F');
        }
        unsigned seen[3] = {0};
        const editor open = typed("rooo", flags, modern);
        explore(&open, "ocngsfzeS\b\033", flags, 4, seen);
    }
    /* Either policy alone reads the key as before. */
    for (unsigned i = 0; i < 2; ++i) {
        const editor e = typed("rooof", i ? SK_NO_SPELL : SK_NO_RESTORE, 0);
        CHECK(e.used == 3 && e.screen[1] == 0xf2 && !e.state.literal);
    }
}

int main(void)
{
    rejected();
    tone_letters();
    continues();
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
