#include "replay.h"

typedef struct {
    sk_state word;
    sk_macro macro;
    uint8_t rules;
} client;

static sk_host_plan press(client *c, uint32_t key, int matches)
{
    sk_host_plan plan;
    CHECK(sk_host_step(&c->word, &c->macro, key, c->rules, matches, &plan));
    c->word = plan.word.next;
    c->macro = plan.macro;
    return plan;
}

static void type(client *c, const char *keys)
{
    while (*keys) press(c, (uint8_t)*keys++, 1);
}

static void mismatch(void)
{
    client c = {0};
    type(&c, "12as");
    CHECK(c.word.length == 1 && c.word.text[0] == 0xe1);
    sk_host_plan p = press(&c, 'd', 0);
    CHECK(p.word.action == SK_EDIT && !p.word.edit.erase_count);
    CHECK(p.word.edit.insert_count == 1 && p.word.edit.insert[0] == 'd');
    CHECK(!c.macro.prefix_length && !strcmp(sk_macro_keys(&c.macro), "d"));
    type(&c, "di");
    CHECK(c.word.length == 2 && c.word.text[0] == 0x111 && c.word.text[1] == 'i');

    p = press(&c, 'a', 0);
    CHECK(p.word.action == SK_EDIT && !p.word.edit.erase_count);
    type(&c, "s");
    CHECK(c.word.length == 1 && c.word.text[0] == 0xe1);
    CHECK(!strcmp(c.macro.keys, "as"));
    p = press(&c, ' ', 0);
    CHECK(p.word.action == SK_PASS && !p.lookup && !c.macro.key_length);

    CHECK(sk_init_options(&c.word, SK_VNI, 1));
    type(&c, "d9");
    press(&c, 'h', 0);
    type(&c, "oa2");
    CHECK(c.word.length == 3 && c.word.text[2] == 0xe0);
    p = press(&c, SK_BACKSPACE, 0);
    CHECK(p.word.action == SK_PASS && !p.word.edit.erase_count);
    CHECK(!c.macro.blocked && !c.macro.key_length);

    sk_state stale = {0};
    CHECK(sk_step(&stale, 't', &p.word));
    stale = p.word.next;
    CHECK(sk_host_step(&stale, NULL, 'w', SK_SIMPLE1, 0, &p));
    CHECK(p.word.next.length == 1 && p.word.next.text[0] == 'w' && !p.macro.key_length);
}

static void isolation(void)
{
    client c = {0};
    type(&c, "tieengs");
    sk_host_plan p = press(&c, '1', 1);
    CHECK(p.word.action == SK_COMMIT && !c.word.length && !c.word.raw_length);
    type(&c, "ba");
    const uint32_t prefix[] = {'t','i',0x1ebf,'n','g','1'};
    CHECK(c.macro.prefix_length == 6);
    CHECK(!memcmp(sk_macro_prefix(&c.macro), prefix, sizeof prefix));
    CHECK(!strcmp(c.macro.keys, "tieengs1ba"));
    CHECK(c.word.raw_length == 2 && c.word.raw[0] == 'b' && c.word.raw[1] == 'a');

    /* Merely previewing a delimiter must not commit or clear anything. */
    CHECK(sk_host_step(&c.word, &c.macro, ' ', 0, 1, &p));
    CHECK(p.lookup && !p.macro.key_length && !strcmp(c.macro.keys, "tieengs1ba"));
    p = press(&c, SK_ESCAPE, 1);
    CHECK(p.word.action == SK_EDIT && !p.word.edit.erase_count && !p.word.edit.insert_count);
    CHECK(c.word.length == 2 && c.word.text[0] == 'b' && c.word.text[1] == 'a');
    CHECK(!press(&c, ' ', 1).lookup);

    type(&c, "bafc");
    p = press(&c, '2', 1);
    CHECK(p.word.action == SK_EDIT_COMMIT);
    CHECK(c.macro.prefix_length == 5 && c.macro.prefix[1] == 'a' && c.macro.prefix[4] == '2');
    type(&c, "as");
    p = press(&c, SK_ESCAPE, 1);
    CHECK(p.word.edit.erase_count == 1 && p.word.edit.insert_count == 2);
    CHECK(c.word.length == 2 && c.word.text[0] == 'a' && c.word.text[1] == 's');
    CHECK(press(&c, SK_ESCAPE, 1).word.action == SK_COMMIT);
    CHECK(!c.macro.blocked && !c.macro.key_length);
    type(&c, "ab");
    CHECK(press(&c, ' ', 1).lookup);

    /* roof2, not the five keys: a macro erases exactly this prefix. */
    type(&c, "rooof");
    p = press(&c, '2', 1);
    const uint32_t roof[] = {'r','o','o','f','2'};
    CHECK(p.word.action == SK_EDIT_COMMIT && !strcmp(c.macro.keys, "rooof2"));
    CHECK(c.macro.prefix_length == 5 && !memcmp(c.macro.prefix, roof, sizeof roof));
    CHECK(press(&c, ' ', 1).lookup);

    /* The same prefix without restoration, and no letter for the second f. */
    c.rules = SK_NO_SPELL | SK_NO_RESTORE;
    const char *const habits[] = {"rooof", "roooff"};
    for (unsigned i = 0; i < 2; ++i) {
        type(&c, habits[i]);
        p = press(&c, '2', 1);
        CHECK(p.word.action == SK_COMMIT && !strncmp(c.macro.keys, habits[i], strlen(habits[i])));
        CHECK(c.macro.prefix_length == 5 && !memcmp(c.macro.prefix, roof, sizeof roof));
        CHECK(press(&c, ' ', 1).lookup);
    }
    c.rules = 0;

    type(&c, "texxt");
    p = press(&c, '1', 1);
    CHECK(p.word.action == SK_COMMIT && !strcmp(c.macro.keys, "texxt1"));
    const uint32_t displayed[] = {'t','e','x','t','1'};
    CHECK(c.macro.prefix_length == 5 && !memcmp(c.macro.prefix, displayed, sizeof displayed));
}

static void tracking(void)
{
    client c = {0};
    CHECK(sk_init(&c.word, SK_VNI));
    type(&c, "12a1");
    CHECK(c.macro.prefix_length == 2 && !strcmp(c.macro.keys, "12a1"));
    CHECK(c.word.length == 1 && c.word.text[0] == 0xe1);
    press(&c, SK_BACKSPACE, 1);
    type(&c, "b");
    CHECK(!press(&c, '.', 1).lookup);

    for (unsigned i = 0; i < SK_CAPACITY; ++i) press(&c, '1', 1);
    CHECK(c.macro.prefix_length == SK_CAPACITY && !c.macro.blocked);
    type(&c, "a1");
    CHECK(c.word.text[0] == 0xe1 && c.macro.blocked);
    CHECK(!press(&c, '\t', 1).lookup);
    type(&c, "a1");
    CHECK(press(&c, '\r', 1).lookup);

    sk_host_plan p;
    for (const char *s = "ABC12"; *s; ++s) {
        CHECK(sk_host_step(NULL, &c.macro, (uint8_t)*s, 0, 1, &p));
        CHECK(p.word.action == SK_PASS);
        c.macro = p.macro;
    }
    CHECK(c.macro.prefix_length == 5 && !strcmp(c.macro.keys, "ABC12"));
    CHECK(sk_host_step(NULL, &c.macro, ' ', 0, 1, &p) && p.lookup);

    memset(&p, 0x55, sizeof p);
    unsigned char saved[sizeof p];
    memcpy(saved, &p, sizeof p);
    CHECK(!sk_host_step(&c.word, &c.macro, 'a', 0, 1, NULL));
    CHECK(!sk_host_step(&c.word, &c.macro, 0xd800, 0, 0, &p));
    CHECK(!sk_host_step(&c.word, NULL, 'a', SK_SIMPLE1, 0, &p));
    c.macro.prefix_length = SK_CAPACITY + 1;
    CHECK(!sk_host_step(&c.word, &c.macro, 'a', 0, 1, &p));
    CHECK(!memcmp(saved, &p, sizeof p));
}

int main(void)
{
    mismatch();
    isolation();
    tracking();
    return 0;
}
