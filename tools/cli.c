#include "skey.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static void print_text(FILE *f, const uint32_t *text, unsigned length)
{
    /* The core generates only ASCII and precomposed Vietnamese (BMP). */
    for (unsigned i = 0; i < length; ++i) {
        uint32_t c = text[i];
        if (c <= 0x7f) {
            fputc((int)c, f);
            continue;
        }
        if (c < 0x800) {
            fputc((int)(0xc0u | (c >> 6)), f);
        } else {
            fputc((int)(0xe0u | (c >> 12)), f);
            fputc((int)(0x80u | ((c >> 6) & 63)), f);
        }
        fputc((int)(0x80u | (c & 63)), f);
    }
}

static void print_committed(const sk_state *s, const sk_edit *edit)
{
    print_text(stdout, s->text, s->length - edit->erase_count);
    print_text(stdout, edit->insert, edit->insert_count);
}

static int step(const sk_state *s, uint32_t key, uint8_t rules, sk_transition *t)
{
    return rules ? sk_step_rules(s, key, rules, t) : sk_step(s, key, t);
}

/* UTF-8 bytes outside the ASCII input alphabet delimit the active word
 * and are forwarded verbatim. No decoding or normalization of caller text. */
static int feed(sk_state *s, unsigned char c, int trace, uint8_t rules)
{
    sk_transition t;
    if (!step(s, c, rules, &t)) return 0;
    if (t.action != SK_EDIT) print_committed(s, &t.edit);
    if (t.action != SK_EDIT) putchar(c);
    if (trace) {
        fprintf(stderr, "%02X %-6s -%u +%u  ", (unsigned)c,
                t.action == SK_PASS ? "pass" : t.action == SK_COMMIT ? "commit" :
                t.action == SK_EDIT_COMMIT ? "restore" : "edit",
                (unsigned)t.edit.erase_count, (unsigned)t.edit.insert_count);
        print_text(stderr, t.next.text, t.next.length);
        fputc('\n', stderr);
    }
    *s = t.next;
    return 1;
}

int main(int argc, char **argv)
{
    uint8_t method = SK_TELEX, modern = 0, rules = 0;
    int trace = 0, i = 1;
    for (; i < argc; ++i) {
        if (!strcmp(argv[i], "--vni")) method = SK_VNI;
        else if (!strcmp(argv[i], "--telex")) method = SK_TELEX;
        else if (!strcmp(argv[i], "--simple1")) rules |= SK_SIMPLE1;
        else if (!strcmp(argv[i], "--simple2")) rules |= SK_SIMPLE2;
        else if (!strcmp(argv[i], "--no-spell")) rules |= SK_NO_SPELL;
        else if (!strcmp(argv[i], "--no-restore")) rules |= SK_NO_RESTORE;
        else if (!strcmp(argv[i], "--strict")) rules |= SK_STRICT;
        else if (!strcmp(argv[i], "--fjwz")) rules |= SK_FJWZ;
        else if (!strcmp(argv[i], "--modern")) modern = 1;
        else if (!strcmp(argv[i], "--trace")) trace = 1;
        else if (!strcmp(argv[i], "--")) { ++i; break; }
        else if (!strcmp(argv[i], "--help")) {
            puts("skey-cli [--telex | --simple1 | --simple2 | --vni] [--modern]\n"
                 "             [--no-spell] [--no-restore] [--strict] [--fjwz] [--trace] [--] [ASCII keystrokes]\n"
                 "Reads UTF-8 stdin if no argument is given. Control bytes 08 and 1B mean Backspace and Escape.");
            return 0;
        } else if (argv[i][0] == '-') return 2;
        else break;
    }
    const unsigned simple = rules & (SK_SIMPLE1 | SK_SIMPLE2);
    if (argc - i > 1 || (simple && method == SK_VNI) ||
        simple == (SK_SIMPLE1 | SK_SIMPLE2)) return 2;
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    sk_state s;
    if (!sk_init_options(&s, method, modern)) return 1;
    if (i < argc) {
        for (const unsigned char *p = (const unsigned char *)argv[i]; *p; ++p)
            if (!feed(&s, *p, trace, rules)) return 1;
    } else {
        int c;
        while ((c = getchar()) != EOF)
            if (!feed(&s, (unsigned char)c, trace, rules)) return 1;
        if (ferror(stdin)) return 1;
    }
    sk_transition end;
    if (!step(&s, ' ', rules, &end)) return 1;
    print_committed(&s, &end.edit);
    if (i < argc) putchar('\n');
    return ferror(stdout) ? 1 : 0;
}
