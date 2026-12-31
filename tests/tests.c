#include "replay.h"

static void invalid(void)
{
    sk_state s;
    sk_transition t;
    CHECK(!sk_init(NULL, SK_TELEX));
    CHECK(!sk_init(&s, 2));
    CHECK(!sk_init_options(&s, SK_TELEX, 2));
    CHECK(!sk_init_options(NULL, SK_VNI, 1));
    CHECK(sk_init(&s, SK_TELEX));
    CHECK(sk_text(&s) == s.text && !sk_text(NULL));
    memset(&t, 0x55, sizeof t);
    unsigned char saved[sizeof t];
    memcpy(saved, &t, sizeof t);
    CHECK(!sk_step(NULL, 'a', &t));
    CHECK(!sk_step(&s, 'a', NULL));
    CHECK(!sk_step(&s, 0xd800, &t));
    CHECK(!sk_step(&s, 0x110000, &t));
    s.modern = 2;
    CHECK(!sk_step(&s, 'a', &t));
    s.modern = 0;
    s.length = 33;
    CHECK(!sk_step(&s, 'a', &t));
    s.length = 1;
    s.raw_length = 255;
    CHECK(!sk_step(&s, 'a', &t));
    s.raw_length = 1;
    s.text[0] = 0xdfff;
    CHECK(!sk_step(&s, 'a', &t));
    CHECK(!memcmp(saved, &t, sizeof t));
}

static void boundaries(void)
{
    editor e = {0};
    CHECK(replay(&e, SK_BACKSPACE).action == SK_PASS);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) CHECK(replay(&e, 'b').action == SK_EDIT);
    CHECK(replay(&e, 'a').action == SK_COMMIT);
    for (unsigned i = 0; i < 1000; ++i) CHECK(replay(&e, 's').action == SK_PASS);
    CHECK(replay(&e, ' ').action == SK_PASS);
    replay(&e, 'a');
    sk_transition t = replay(&e, 's');
    CHECK(t.edit.erase_count == 1 && t.edit.insert_count == 1 && t.edit.insert[0] == 0xe1);
    CHECK(replay(&e, 0x1f680).action == SK_COMMIT);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) replay(&e, 'b');
    CHECK(replay(&e, SK_BACKSPACE).action == SK_EDIT && e.used == SK_CAPACITY - 1);
    CHECK(replay(&e, ' ').action == SK_COMMIT);

    /* dadad cancels the stroke, leaving dâd. Capacity counts raw keys. */
    for (unsigned i = 0; i < SK_CAPACITY/2; ++i) {
        replay(&e, 'd');
        replay(&e, 'a');
    }
    CHECK(e.state.raw_length == SK_CAPACITY && e.used == SK_CAPACITY - 2);
    CHECK(e.screen[0] == 'd' && e.screen[1] == 0xe2 && e.screen[2] == 'd');
    CHECK(replay(&e, SK_BACKSPACE).action == SK_EDIT);
    CHECK(e.used == SK_CAPACITY - 3 && e.state.raw_length == e.used);
    CHECK(replay(&e, SK_ESCAPE).action == SK_EDIT);
    CHECK(replay(&e, '\n').action == SK_COMMIT);

    /* Test stale/failing delivery: discard a preview rather than committing. */
    replay(&e, 'a');
    CHECK(sk_step(&e.state, 's', &t));
    CHECK(e.state.text[0] == 'a');
    CHECK(sk_init(&e.state, SK_TELEX));
    e.used = 0;
    t = replay(&e, 's');
    CHECK(!t.edit.erase_count && e.screen[0] == 's');

    editor other = {0};
    CHECK(sk_init(&other.state, SK_VNI));
    replay(&other, 'a');
    replay(&other, '1');
    CHECK(other.screen[0] == 0xe1 && e.screen[0] == 's');
}

static void cancellation(void)
{
    const char *raw[] = {"texxt", "wwe", "dddo"};
    const char *shown[] = {"text", "we", "do"};
    for (unsigned i = 0; i < sizeof raw / sizeof *raw; ++i) {
        editor e = {0};
        const char *p = raw[i];
        while (p[1]) replay(&e, (uint8_t)*p++);
        CHECK(e.state.literal == SK_CANCELLED);
        sk_transition t = replay(&e, (uint8_t)*p);
        CHECK(t.action == SK_EDIT && !t.edit.erase_count && t.edit.insert_count == 1);
        CHECK(t.edit.insert[0] == (uint8_t)*p && e.state.literal == SK_PLAIN);
        CHECK(e.used == strlen(shown[i]) && e.state.raw_length == strlen(raw[i]));
        for (unsigned j = 0; j < e.used; ++j) CHECK(e.screen[j] == (uint8_t)shown[i][j]);
        CHECK(replay(&e, SK_ESCAPE).action == SK_EDIT);
        for (unsigned j = 0; j < e.used; ++j) CHECK(e.screen[j] == (uint8_t)raw[i][j]);
        CHECK(replay(&e, SK_ESCAPE).action == SK_COMMIT);
    }
}

static void escape(void)
{
    editor e = {0};
    CHECK(replay(&e, SK_ESCAPE).action == SK_PASS);
    replay(&e, 'a');
    replay(&e, 's');
    CHECK(e.used == 1 && e.screen[0] == 0xe1);
    CHECK(replay(&e, SK_ESCAPE).action == SK_EDIT);
    CHECK(e.state.literal == SK_EXPLICIT && e.used == 2);
    CHECK(replay(&e, SK_ESCAPE).action == SK_COMMIT);
    CHECK(!e.state.length && !e.state.literal);
    CHECK(replay(&e, SK_ESCAPE).action == SK_PASS);

    /* The first Escape still locks a composing word to literal input. */
    replay(&e, 'a');
    CHECK(replay(&e, SK_ESCAPE).action == SK_EDIT);
    replay(&e, 's');
    CHECK(e.used == 2 && e.screen[1] == 's');
    CHECK(replay(&e, SK_ESCAPE).action == SK_COMMIT);

    for (const char *p = "street"; *p; ++p) replay(&e, *p);
    CHECK(e.state.literal == SK_RESTORED && e.used == 6);
    CHECK(replay(&e, SK_ESCAPE).action == SK_COMMIT);

    for (const char *p = "basq"; *p; ++p) replay_rules(&e, *p, SK_NO_RESTORE);
    CHECK(e.state.literal == SK_PLAIN && e.screen[1] == 0xe1);
    CHECK(replay_rules(&e, SK_ESCAPE, SK_NO_RESTORE).action == SK_EDIT);
    CHECK(e.used == 4 && e.screen[1] == 'a' && e.screen[2] == 's');
    CHECK(replay_rules(&e, SK_ESCAPE, SK_NO_RESTORE).action == SK_COMMIT);

    /* w -> ư changes the scalar without changing the length. */
    replay_rules(&e, 'w', SK_NO_RESTORE);
    replay_rules(&e, 'q', SK_NO_RESTORE);
    CHECK(e.state.literal == SK_PLAIN && e.used == 2 && e.screen[0] == 0x1b0);
    CHECK(replay_rules(&e, SK_ESCAPE, SK_NO_RESTORE).action == SK_EDIT);
    CHECK(e.screen[0] == 'w' && e.screen[1] == 'q');
}

static editor typed(uint8_t method, const char *keys)
{
    editor e = {0};
    CHECK(sk_init(&e.state, method));
    while (*keys) replay(&e, (uint8_t)*keys++);
    return e;
}

static void restoration(void)
{
    static const struct { uint8_t method; const char *keys, *same; } cases[] = {
        {SK_TELEX, "truowngfq\b", "truowngf"}, {SK_VNI, "truo7ng2q\b", "truo7ng2"},
        {SK_TELEX, "khoongb\b", "khoong"}, {SK_TELEX, "tieengsd\bf", "tieengsf"},
        {SK_TELEX, "tieengsd\bs", "tieengss"}, {SK_TELEX, "truowngfqx\b\b", "truowngf"},
        {SK_TELEX, "truowngfqx\b", "truowngfq"}, {SK_TELEX, "street\b", "stree"},
        {SK_TELEX, "f\btieengs", "tieengs"}, {SK_TELEX, "bq\bq\b\b", ""},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const editor a = typed(cases[i].method, cases[i].keys);
        const editor b = typed(cases[i].method, cases[i].same);
        CHECK(equal_state(&a.state, &b.state));
    }
    editor e = typed(SK_TELEX, "truowngfqx\b");
    CHECK(e.state.literal == SK_RESTORED && e.used == 9);
    CHECK(replay(&e, SK_ESCAPE).action == SK_COMMIT);

    /* One Backspace rewrites the suffix from the first changed vowel. */
    e = typed(SK_TELEX, "truowngfq");
    sk_transition t = replay(&e, SK_BACKSPACE);
    CHECK(t.edit.erase_count == 7 && t.edit.insert_count == 4 && t.edit.insert[0] == 0x1b0);

    /* Deleting from a cancelled word rebases raw on display text. Retyping
     * that text would bring the circumflex back, so stay literal. */
    e = typed(SK_TELEX, "xooong\bgs");
    CHECK(e.used == 5 && e.screen[2] == 0xf3 && !e.state.literal);
    replay(&e, 'q');
    CHECK(e.state.literal == SK_PLAIN);
    replay(&e, SK_BACKSPACE);
    CHECK(e.used == 6 && e.screen[1] == 'o' && e.screen[2] == 'o' && e.screen[5] == 's');

    /* A full history can still be taken apart, one raw key at a time. */
    e = typed(SK_TELEX, "truowngf");
    while (e.state.raw_length < SK_CAPACITY) replay(&e, 'q');
    while (e.state.raw_length > 9) CHECK(replay(&e, SK_BACKSPACE).next.literal == SK_RESTORED);
    replay(&e, SK_BACKSPACE);
    CHECK(e.used == 6 && e.screen[3] == 0x1edd && !e.state.literal);
}

/* Every key counts for Escape, but the o that took the hat back is no letter. */
static void third_o_keys(void)
{
    static const struct { const char *keys, *shown; uint8_t literal; } cases[] = {
        {"toool", "tool", SK_RESTORED}, {"toool\b", "too", SK_COMPOSING}, {"toools\b\b", "too", SK_COMPOSING},
        {"toool\033", "toool", SK_EXPLICIT}, {"toool\b\033", "tooo", SK_EXPLICIT}, {"tooo\033", "tooo", SK_EXPLICIT},
        {"toool\033\b", "tooo", SK_EXPLICIT}, {"TOOOL", "TOOL", SK_RESTORED}, {"tOool", "tOol", SK_RESTORED},
        {"dooorm", "doorm", SK_RESTORED}, {"dooorma\b", "doorm", SK_RESTORED}, {"dooodl", "doodl", SK_RESTORED},
        {"wooo", "woo", SK_RESTORED}, {"woood\b", "woo", SK_RESTORED}, {"tooi\bol", "tool", SK_RESTORED},
        {"toooloooo\b", "toolooo", SK_RESTORED}, {"looool", "looool", SK_RESTORED}, {"morozov", "morozov", SK_RESTORED},
        /* The horn of qươ takes the first o, so the third is a key like any other. */
        {"qwoool", "qwool", SK_RESTORED}, {"qwooot", "qwooot", SK_RESTORED}, {"qwooot\bl", "qwool", SK_RESTORED},
        {"xooong\bgq", "xoongq", SK_PLAIN}, {"xooong\b\bol", "xoool", SK_PLAIN},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const editor e = typed(SK_TELEX, cases[i].keys);
        CHECK(e.used == strlen(cases[i].shown) && e.state.literal == cases[i].literal);
        for (unsigned j = 0; j < e.used; ++j) CHECK(e.screen[j] == (uint8_t)cases[i].shown[j]);
    }
    /* The boundary says it with an edit: ròo becomes roof, too stays. */
    editor e = typed(SK_TELEX, "rooof");
    sk_transition t = replay(&e, ' ');
    CHECK(t.action == SK_EDIT_COMMIT && t.edit.erase_count == 2 && t.edit.insert_count == 3);
    CHECK(t.edit.insert[0] == 'o' && t.edit.insert[1] == 'o' && t.edit.insert[2] == 'f');
    e = typed(SK_TELEX, "tooo");
    CHECK(replay(&e, ' ').action == SK_COMMIT);
    static const char *const horned[] = {"qwoooc", "qwooow"};
    for (unsigned i = 0; i < 2; ++i) {
        e = typed(SK_TELEX, horned[i]);
        t = replay(&e, ' ');
        CHECK(t.action == SK_EDIT_COMMIT && t.edit.insert_count == 5 && !e.used);
        for (unsigned j = 0; j < 5; ++j) CHECK(t.edit.insert[j] == (uint8_t)horned[i][j + 1]);
    }
    e = typed(SK_VNI, "booo");
    CHECK(e.used == 4 && e.state.literal == SK_RESTORED);
}

int main(void)
{
    invalid();
    boundaries();
    cancellation();
    escape();
    restoration();
    third_o_keys();
    const char keys[] = "aawweeeioousfrxjzddAIOUqugntmhpc0123456789aou\b\033 .,\n";
    uint32_t seed = 15987;
    for (unsigned mode = 0; mode < 4; ++mode) {
        editor e = {0};
        CHECK(sk_init_options(&e.state, (uint8_t)(mode & 1), (uint8_t)(mode >> 1)));
        for (unsigned i = 0; i < 500000; ++i) {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            replay(&e, (uint8_t)keys[seed % (sizeof keys - 1)]);
        }
    }
    printf("2,000,000 deterministic transitions passed. State %zu B, plan %zu B.\n",
           sizeof(sk_state), sizeof(sk_transition));
    return 0;
}
