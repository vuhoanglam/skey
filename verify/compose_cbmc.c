/* Include production code to reach its file-local helpers. The grammar
 * supplies the display bound; appending may require one more scan slot. */
#include "compose.c"
#include "automata.inc"
#include <assert.h>

enum { MAX_DISPLAY = SK_LONGEST };
_Static_assert((int)MAX_DISPLAY < SK_CAPACITY, "composition needs one free slot");

extern sk_state nondet_state(void);
extern uint8_t nondet_u8(void);

static int scalar(uint32_t x)
{
    return x < 0xd800u || (x >= 0xe000u && x < 0x110000u);
}

/* All keys, methods, styles and old raw slots. The caller has appended
 * the key, and the displayed prefix is fixed by each entry point. */
static sk_state check_step(sk_state s)
{
    __CPROVER_assume(s.method <= SK_VNI && s.modern <= 1 && s.literal == SK_COMPOSING);
    __CPROVER_assume(s.length < s.raw_length && s.raw_length <= SK_CAPACITY);
    assert(s.length <= MAX_DISPLAY);
    for (unsigned i = 0; i < s.length; ++i)
        __CPROVER_assume(scalar(s.text[i]));
    uint32_t key = s.raw[s.raw_length - 1];
    __CPROVER_assume(scalar(key));
    sk_state prior = s;
    /* An arbitrary array index checks every raw slot and every live scalar. */
    unsigned i = nondet_u8();
    __CPROVER_assume(i < SK_CAPACITY);
    /* Showing the keys copies each one to its own place. */
    if (i < s.raw_length) __CPROVER_assume(scalar(s.raw[i]));
    sk_compose(&s, key);
    assert(s.modern == prior.modern);
    assert(s.method == prior.method && s.raw_length == prior.raw_length);
    assert(s.raw[i] == prior.raw[i]);
    assert(s.literal == SK_COMPOSING || s.literal == SK_CANCELLED);
    /* One letter at most, or the keys themselves. */
    assert(s.length && prior.length <= s.length);
    if (s.length > prior.length + 1) assert(s.length == s.raw_length);
    assert(s.length <= s.raw_length);
    if (i < s.length) assert(scalar(s.text[i]));
    return s;
}

/* Preserve unrestricted scalar coverage on empty and one-letter states. */
int main(void)
{
    sk_state s = nondet_state();
    __CPROVER_assume(s.length < 2);
    check_step(s);
    return 0;
}

/* Each longer prefix of nghiêng (up to the full seven-scalar syllable)
 * takes an arbitrary key, including late modifiers after n or ng. */
void check_long(void)
{
    sk_state s = nondet_state();
    const uint32_t word[] = {'n', 'g', 'h', 'i', 0xea, 'n', 'g'};
    _Static_assert(sizeof word / sizeof *word == MAX_DISPLAY, "update longest witness");
    for (unsigned i = 0; i < MAX_DISPLAY; ++i) s.text[i] = word[i];
    __CPROVER_assume(s.length >= 2 && s.length <= MAX_DISPLAY);
    sk_state out = check_step(s);
    uint32_t k = s.raw[s.raw_length - 1];
    if (s.length == MAX_DISPLAY && k == (s.method == SK_TELEX ? 's' : '1')) {
        assert(out.length == MAX_DISPLAY && out.literal == SK_COMPOSING);
        for (unsigned i = 0; i < MAX_DISPLAY; ++i)
            assert(out.text[i] == (i == 4 ? 0x1ebf : word[i]));
    }
}

/* Specification scans forwards. Use the production form classification,
 * but derive the last run, onset exclusion and legal endings independently. */
void check_nucleus(void)
{
    sk_state s = nondet_state();
    unsigned n = s.length;
    __CPROVER_assume(n <= MAX_DISPLAY + 1);
    unsigned run = 0, end = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (form(s.text[i]) == NONE) continue;
        if (i != end) run = i;
        end = i + 1;
    }
    unsigned suffix = n - end;
    unsigned a = suffix ? s.text[end] | 32u : 0;
    unsigned b = suffix == 2 ? s.text[end + 1] | 32u : 0;
    int legal = !suffix ||
        (suffix == 1 && (a == 'm' || a == 'n' || a == 't' || a == 'p' || a == 'c')) ||
        (suffix == 2 && ((b == 'h' && (a == 'c' || a == 'n')) ||
                         (b == 'g' && a == 'n')));
    assert(final_ok(s.text + end, suffix) == legal);
    if (run && end > run + 1) {
        uint32_t onset = s.text[run - 1] | 32u;
        unsigned first = form(s.text[run]) / 12;
        if ((onset == 'q' && first == U) || (onset == 'g' && first == I)) ++run;
    }
    nucleus v = find_nucleus(s.text, n);
    int valid = legal && end && end - run <= 3;
    assert(v.start == (valid ? run : 0));
    assert(v.end == (valid ? end : 0));
}

extern _Bool nondet_bool(void);

/* A horn modifier on uo, with either, both or neither horn already set.
 * Only open h/kh/th takes a single horn. Cover case and cancellation. */
void check_shape(void)
{
    unsigned onset = nondet_u8();
    __CPROVER_assume(onset <= 4);
    unsigned start = onset < 2 ? 1 : 2;
    _Bool closed = nondet_bool(), telex = nondet_bool();
    _Bool left = nondet_bool(), right = nondet_bool();
    unsigned x = nondet_bool() ? 0 : 6, y = nondet_bool() ? 0 : 6;
    uint32_t p[] = {'h', 'h', 'n', 'n', 'n'};
    const uint32_t initial[] = {'h', 'b', 'k', 't', 'p'};
    p[0] = initial[onset];
    p[start] = forms[(left ? U_HORN : U) * 12u + x];
    p[start + 1] = forms[(right ? O_HORN : O) * 12u + y];
    nucleus v = {start, start + 2};
    unsigned n = v.end + closed;
    int single = !closed && (onset == 0 || onset == 2 || onset == 3);
    int cancel = right && (single || left);
    int action = modify_shape(p, v, n, telex, telex ? 'w' : '7');
    assert(action == (cancel ? ESCAPED : CHANGED));
    assert(p[start] == forms[(single || cancel ? U : U_HORN) * 12u + x]);
    assert(p[start + 1] == forms[(cancel ? O : O_HORN) * 12u + y]);
    assert(p[0] == initial[onset] && (start == 1 || p[1] == 'h'));
    assert(p[v.end] == 'n');
}

/* Composition examples start before the decisive key. Each call really
 * appends to raw, and a cancellation fails even if the text looks right. */
static void press(sk_state *s, uint32_t key)
{
    assert(s->raw_length < SK_CAPACITY && s->length <= MAX_DISPLAY);
    s->raw[s->raw_length++] = key;
    sk_compose(s, key);
    assert(s->literal == SK_COMPOSING);
    assert(s->length <= s->raw_length);
}

void check_horns(void)
{
    /* Open thuơ becomes thương on extension; ưo also completes before
     * an offglide or coda. */
    sk_state s = {.text = {'t','h','u','o'}, .raw = {'t','h','u','o'},
                  .length = 4, .raw_length = 4, .method = nondet_bool()};
    press(&s, s.method == SK_TELEX ? 'w' : '7');
    assert(s.length == 4 && s.text[2] == 'u' && s.text[3] == 0x1a1);
    press(&s, 'n');
    assert(s.length == 5 && s.text[2] == 0x1b0 && s.text[3] == 0x1a1 && s.text[4] == 'n');

    sk_state t = {.text = {0x1b0,'o'}, .raw = {'u','w','o'}, .length = 2, .raw_length = 3};
    uint32_t key = nondet_bool() ? 'n' : nondet_bool() ? 'i' : 'u';
    press(&t, key);
    assert(t.length == 3 && t.text[0] == 0x1b0 && t.text[1] == 0x1a1 && t.text[2] == key);
}

void check_transfer(void)
{
    _Bool qu = nondet_bool();
    unsigned tone = nondet_u8();
    __CPROVER_assume(1 <= tone && tone <= 5);
    sk_state s = {.text = {qu ? 'q' : 'g', forms[(qu ? U : I) * 12u + tone]},
                  .length = 2, .raw_length = 3, .method = nondet_bool(), .modern = nondet_bool()};
    s.raw[0] = s.text[0];
    s.raw[1] = qu ? 'u' : 'i';
    const uint32_t marks[] = {0, 's', 'f', 'r', 'x', 'j'};
    s.raw[2] = s.method == SK_TELEX ? marks[tone] : '0' + tone;
    press(&s, 'a');
    assert(s.length == 3 && s.text[0] == (qu ? 'q' : 'g'));
    assert(s.text[1] == (qu ? 'u' : 'i') && s.text[2] == forms[tone]);
}

/* khongo: every tone, both kinds of coda, all three vowels, one arbitrary edge
 * at a time. A stop takes the hat only with a tone it can carry. A letter that
 * cannot follow returns the keys, one that can keeps the hat. */
void check_late_hat(void)
{
    const uint32_t vowel[] = {'a', 'e', 'o'}, marks[] = {0, 's', 'f', 'r', 'x', 'j'};
    const unsigned plain[] = {A, E, O}, hat[] = {A_HAT, E_HAT, O_HAT};
    unsigned which = nondet_u8(), tone = nondet_u8();
    _Bool stop = nondet_bool(), late = nondet_bool(), follow = nondet_bool();
    __CPROVER_assume(which < 3 && tone < 6 && (!late || !tone));
    uint32_t v = vowel[which], coda = stop ? 't' : 'n';
    sk_state s = {.text = {'m', forms[(late ? hat : plain)[which] * 12u + tone], coda},
                  .raw = {'m', v, coda, late ? v : marks[tone]},
                  .length = 3, .raw_length = late || tone ? 4 : 3};
    int fits = late ? !stop && follow : !stop || !tone || tone == 1 || tone == 5;
    /* mâng and mông, but mênh. */
    uint32_t key = !late ? v : fits == (which == 1) ? 'h' : 'g';
    press(&s, key);
    assert(s.length == (late ? fits ? 4 : 5 : fits ? 3 : 4));
    assert(s.text[0] == 'm' && s.text[2] == coda);
    assert(s.text[1] == forms[(fits ? hat : plain)[which] * 12u + tone]);
    if (late && !fits) assert(s.text[3] == v);
    if (late || !fits) assert(s.text[s.length - 1] == key);
}

/* monsoo and monoss show the keys, tomo + o only loses its hat. */
void check_foreign(void)
{
    const uint32_t vowel[] = {'a', 'e', 'o'}, marks[] = {0, 's', 'f', 'r', 'x', 'j'};
    const unsigned hat[] = {A_HAT, E_HAT, O_HAT};
    unsigned which = nondet_u8(), tone = nondet_u8(), i = nondet_u8();
    _Bool last = nondet_bool();
    __CPROVER_assume(which < 3 && tone < 6 && i < 6);
    uint32_t v = vowel[which], mark = marks[tone];
    sk_state s = {.text = {'m', forms[hat[which] * 12u + tone], 'n'},
                  .raw = {'m', v, 'n', v}, .length = 3, .raw_length = 4};
    if (tone) {
        s.raw[3] = last ? v : mark;
        s.raw[4] = last ? mark : v;
        s.raw_length = 5;
    }
    uint32_t key = tone && last ? mark : v;
    s.raw[s.raw_length++] = key;
    sk_compose(&s, key);
    assert(s.literal == SK_CANCELLED && s.length == (tone ? 6 : 4));
    if (i < s.length) assert(s.text[i] == s.raw[i]);
}

/* baóc, muán and hoán without the coda, every tone and both styles. The rest
 * keeps its letters, and a word whose tone is already in place stays. */
void check_retone(void)
{
    const uint32_t pairs[][3] = {{'b', A, O}, {'m', U, A}, {'c', I, A}, {'h', O, A}, {'q', U, A}};
    unsigned which = nondet_u8(), tone = nondet_u8();
    _Bool modern = nondet_bool(), placed = nondet_bool();
    __CPROVER_assume(which < 5 && tone < 6);
    const uint32_t *w = pairs[which];
    /* hoá in the modern style, and quá, whose u belongs to the onset. */
    int second = which == 4 || (which == 3 && modern);
    int before = placed ? second : 1;
    sk_state s = {.text = {w[0], forms[w[1] * 12u + (before ? 0 : tone)],
                           forms[w[2] * 12u + (before ? tone : 0)]},
                  .length = 3, .raw_length = 3, .modern = modern};
    sk_retone(&s);
    assert(s.length == 3 && s.raw_length == 3 && s.text[0] == w[0]);
    assert(s.text[1] == forms[w[1] * 12u + (second ? 0 : tone)]);
    assert(s.text[2] == forms[w[2] * 12u + (second ? tone : 0)]);
}

/* Any keys and any display up to a full syllable and one more key, in place or
 * not, and any later keys within that bound, which are letters. The specification scans forwards for the last run of plain o in each.
 * Two on screen from exactly three keys, or from a hat a deletion left and one
 * key, is the hat taken back. Everything else is the keys unchanged. */
void check_spelt(void)
{
    sk_state s = nondet_state();
    __CPROVER_assume(s.method <= SK_VNI && s.length && s.length <= s.raw_length);
    const uint8_t count = nondet_u8();
    __CPROVER_assume(s.raw_length <= count && count <= MAX_DISPLAY + 1);
    unsigned shown = 0, typed = 0, end = 0;
    for (unsigned i = 0; i < count; ++i) __CPROVER_assume(scalar(s.raw[i]));
    for (unsigned i = 0; i < s.raw_length; ++i) {
        __CPROVER_assume(i >= s.length || scalar(s.text[i]));
        if (i < s.length && form(s.text[i]) / 12 == O)
            shown = i && form(s.text[i-1]) / 12 == O ? shown + 1 : 1;
        if (form(s.raw[i]) / 12 == O) {
            typed = i && end == i ? typed + 1 : 1;
            end = i + 1;
        }
    }
    const int back = s.method == SK_TELEX && shown == 2;
    const int third = back && typed == 3;
    const int hat = back && typed == 1 && end > 1 && form(s.raw[end-2]) / 12 == O_HAT;
    const sk_state prior = s;
    uint32_t other[SK_CAPACITY];
    uint32_t *text = nondet_bool() ? s.text : other;
    const unsigned n = sk_spelt(&s, count, text);
    assert(n == count - (unsigned)third && n);
    unsigned i = nondet_u8();
    __CPROVER_assume(i < n);
    assert(s.raw[i] == prior.raw[i] && s.raw_length == prior.raw_length);
    const uint32_t key = prior.raw[i + (third && i + 2 >= end)];
    assert(text[i] == (hat && i + 2 == end ? forms[O * 12u + form(key) % 12] : key));
}

/* Any display up to a full syllable and one more letter, any key and method.
 * The specification scans forwards for the last two adjacent o, whatever their
 * tone. check_nucleus covers where the vowel is; here it must have no tone. */
void check_tone_letter(void)
{
    sk_state s = nondet_state();
    __CPROVER_assume(s.method <= SK_VNI && s.length <= MAX_DISPLAY + 1);
    const uint32_t key = nondet_state().raw[0];
    const unsigned n = s.length;
    unsigned end = 0;
    _Bool plain = 0;
    for (unsigned i = 0; i < n; ++i) {
        __CPROVER_assume(scalar(s.text[i]));
        if (!i || form(s.text[i-1]) / 12 != O || form(s.text[i]) / 12 != O) continue;
        end = i + 1;
        plain = (s.text[i-1] == 'o' || s.text[i-1] == 'O') && (s.text[i] == 'o' || s.text[i] == 'O');
    }
    const uint32_t a = end < n ? s.text[end] : 0, b = end + 1 < n ? s.text[end + 1] : 0;
    int tone = 0;
    const char marks[] = "sfrxjzSFRXJZ";
    for (unsigned i = 0; i < 6; ++i)
        if (key == (uint32_t)marks[i] || key == (uint32_t)marks[i + 6]) tone = 1;
    const sk_state prior = s;
    const nucleus v = find_nucleus(prior.text, n);
    /* c or ng ends the word, or the vowel to mark is past the ng. */
    const int coda = (n == end + 1 && (a == 'c' || a == 'C')) ||
                     ((n == end + 2 || v.start >= end + 2) &&
                      (a == 'n' || a == 'N') && (b == 'g' || b == 'G'));
    _Bool toned = 0;
    for (unsigned i = 0; i < n; ++i)
        if (i >= v.start && i < v.end && form(prior.text[i]) % 6) toned = 1;
    const int letter = sk_tone_is_letter(&s, key);
    assert(!!letter == (s.method == SK_TELEX && tone && plain && !coda && v.end && !toned));
    unsigned i = nondet_u8();
    __CPROVER_assume(i < SK_CAPACITY);
    assert(s.text[i] == prior.text[i] && s.length == n);
}

/* Check one arbitrary edge of each three-step trace, with the preceding
 * expected display as input. This keeps a single composer in the formula. */
void check_double_o(void)
{
    _Bool x = nondet_bool();
    unsigned step = nondet_u8();
    __CPROVER_assume(step < 3);
    uint32_t onset = x ? 'x' : 'c', coda = x ? 'n' : 'c';
    sk_state s = {.text = {onset, step ? 'o' : 0xf4, step ? 'o' : 0, step == 2 ? coda : 0},
                  .raw = {onset,'o','o',step ? 'o' : 0,step == 2 ? coda : 0},
                  .length = (uint8_t)(2 + step), .raw_length = (uint8_t)(3 + step)};
    uint32_t key = step == 0 ? 'o' : step == 1 ? coda : x ? 'g' : 's';
    press(&s, key);
    assert(s.length == (step == 0 ? 3 : step == 2 && x ? 5 : 4));
    assert(s.text[0] == onset && s.text[1] == 'o');
    assert(s.text[2] == (step == 2 && !x ? 0xf3 : 'o'));
    if (step) assert(s.text[3] == coda);
    if (step == 2 && x) assert(s.text[4] == 'g');
}
