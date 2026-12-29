// Headless TSF dispatch test. Model an editor applying each suffix edit
// and inserting the original key only when the service returns FALSE.
#include "key.hpp"
#include "formats.hpp"
#ifdef _WIN32
#include "settings.hpp"
#endif
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace sk_win;

static void check(bool ok, int line) {
    if (ok) return;
    std::fprintf(stderr, "TSF key dispatch failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

struct Editor {
    std::u32string text;
    sk_state state{};

    explicit Editor(uint8_t method, uint8_t modern=0) {
        CHECK(sk_init_options(&state, method, modern));
    }

    uint8_t key(char32_t c) {
        sk_transition test{}, plan{};
        const bool route = preview(state, c, test);
        CHECK(preview(state, c, plan) == route);
        CHECK(test.action == plan.action);
        CHECK(!consumes_key(plan, false)); // TSF lock refused
        const bool write = route && needs_write(plan);
        if (write) {
            CHECK(plan.edit.erase_count <= text.size());
            text.resize(text.size() - plan.edit.erase_count);
            for (unsigned i = 0; i < plan.edit.insert_count; ++i)
                text.push_back(static_cast<char32_t>(plan.edit.insert[i]));
        }
        if (route) state = plan.next;
        if (!consumes_key(plan, write)) text.push_back(c);
        return plan.action;
    }
};

static sk_host_plan token(const std::string &keys, uint8_t method=SK_TELEX,
                          uint8_t rules=0, bool vietnamese=true) {
    sk_host_plan current{};
    CHECK(sk_init(&current.word.next,method));
    for (unsigned char c:keys) {
        sk_host_plan plan{};
        previewInput(current.word.next,current.macro,c,plan,rules,vietnamese,true);
        current=plan;
    }
    return current;
}
static sk_state typeToken(const std::string &keys, uint8_t method=SK_TELEX, uint8_t rules=0) {
    return token(keys,method,rules).word.next;
}

// Model a TSF client with a live word at [2,5). Inserting a suggestion
// moves only the forward end of [5,5). Selecting old text moves neither.
struct Document {
    std::wstring text = L"x ban";
    size_t pin = 5, end = 5, caret = 5;
    std::wstring selected;
    bool empty = true;

    bool atStart() const { return pin == caret; }
    bool atEnd() const { return end == caret + selected.size(); }
    bool readPrefix(wchar_t *out, uint8_t n) const {
        if (caret < n || caret > text.size()) return false;
        return text.copy(out, n, caret-n) == n;
    }
    bool suggestion() const {
        return inlineSuggestion(selected.data(), static_cast<unsigned long>(selected.size()));
    }
};

static void checkRangeOwnership() {
    const auto original = typeToken("ban");
    sk_transition plan{};
    CHECK(revisesWord(original, 's', 0, plan));
    Document doc;
    auto valid = [&] { return verifiedTarget(doc, original, 's', plan, true); };
    CHECK(valid());
    doc.caret = 4;
    CHECK(!valid()); // moved pointer
    doc.caret = 5;
    doc.text = L"x ben";
    CHECK(!valid()); // same pointer, new text
    doc.text = L"x ban ban";
    doc.caret = 9;
    CHECK(!valid()); // same word elsewhere
    doc.caret = 5;
    doc.text = L"x ban";
    doc.selected = L"ana";
    doc.empty = false;
    CHECK(!valid()); // user-selected pre-existing text
    doc.end = 8;
    CHECK(valid()); // app-inserted suggestion now exactly spans the selection
    CHECK(!verifiedTarget(doc, original, 's', plan, false));
    CHECK(!verifiedTarget(doc, original, SK_BACKSPACE, plan, true));
    CHECK(!verifiedTarget(doc, original, SK_ESCAPE, plan, true));
    CHECK(verifiedTarget(doc, {}, 's', plan, true));
    doc.selected = L"\n12";
    CHECK(!valid());
    doc.selected = L"ana";
    doc.text = L"x ben";
    CHECK(!valid());
    CHECK(!consumes_key(plan, false)); // stale mark or refused write
    CHECK(consumes_key(plan, true));   // host lost its caret after writing
    doc.text = L"x ban";
    plan.action = SK_EDIT_COMMIT;
    CHECK(!valid()); // never replace a selection when expanding a macro
    CHECK(!consumes_key(plan, true)); // one delimiter, supplied by the editor
    CHECK(!consumes_key(plan, false));
}

static void inputPolicies() {
    sk_transition plan{};
    sk_state word = typeToken("as");
    CHECK(word.length == 1 && word.text[0] == 0xe1);
    CHECK(macroTrigger(token("as").macro)==L"as");
    CHECK(token("as\x1b").macro.blocked);
    CHECK(macroTrigger(token("a1", SK_VNI).macro)==L"a1");
    CHECK(macroTrigger(token("ABC12").macro)==L"ABC12");
    CHECK(token("abc1\b").macro.blocked && !token("abc1\b ").macro.blocked);
    CHECK(typeToken("12tieengs").text[2]==0x1ebf);
    CHECK(typeToken("12tie61ng", SK_VNI).text[2]==0x1ebf);
    CHECK(macroTrigger(token("123abc", SK_VNI).macro)==L"123abc");
    auto english=token("test", SK_TELEX, 0, false);
    CHECK(macroTrigger(english.macro)==L"test" && !english.word.next.length);
    CHECK(token("test ", SK_TELEX, 0, false).lookup);
    for (const auto ch : {32, 9, 13, 10, 33, 44, 46, 95}) CHECK(token(std::string("a")+char(ch)).lookup);
    for (const auto ch : {0, 8, 27, 48, 65, 97, 0xe9}) CHECK(!token(std::string("a")+char(ch)).lookup);
    auto full=std::string(SK_CAPACITY, '1');
    CHECK(token(full+"2").macro.blocked && !token(full+"23 ").lookup);
    auto mixed=token("tieengs1ba");
    CHECK(mixed.macro.prefix_length==6 && mixed.macro.prefix[2]==0x1ebf);
    CHECK(mixed.word.next.raw_length==2);
    auto escaped=token("tieengs1ba\x1b");
    CHECK(!escaped.word.edit.erase_count && escaped.word.next.length==2 && escaped.macro.blocked);
    sk_host_plan fresh{};
    CHECK(previewInput(mixed.word.next,mixed.macro,'d',fresh,0,true,true,false));
    CHECK(fresh.word.next.length==1 && macroTrigger(fresh.macro)==L"d");

    CHECK(typeToken("w", SK_TELEX, SK_SIMPLE1).text[0] == 'w');
    CHECK(typeToken("tw", SK_TELEX, SK_SIMPLE2).text[1] == 0x1b0);
    CHECK(typeToken("fas", SK_TELEX, SK_FJWZ).text[1] == 0xe1);
    word = typeToken("bafc", SK_TELEX, SK_NO_RESTORE);
    CHECK(preview(word, ' ', plan, SK_NO_RESTORE) && plan.action == SK_COMMIT);

    CHECK(inlineSuggestion(L"ple.com", 7));
    CHECK(!inlineSuggestion(L"", 0));
    CHECK(!inlineSuggestion(L"one\ntwo", 7));
    CHECK(!inlineSuggestion(L"\ufffc", 1));
    CHECK(!inlineSuggestion(std::wstring(513, L'a').data(), 513));
    word = typeToken("ban");
    CHECK(revisesWord(word, 's', 0, plan) && plan.next.text[1] == 0xe1);
    CHECK(!revisesWord(word, 'g', 0, plan)); // appending a letter never reopens
    CHECK(!revisesWord(word, 's', SK_STRICT, plan));
    CHECK(!revisesWord(word, SK_ESCAPE, 0, plan));
    word = typeToken("ban", SK_VNI);
    CHECK(revisesWord(word, '2', 0, plan) && plan.next.text[1] == 0xe0);

#ifdef _WIN32
    Preferences p;
    CHECK(p.flags() == (SK_NO_SPELL | SK_NO_RESTORE));
    p.games = p.remember = p.macros = p.macrosOff = true;
    p.entries=std::make_shared<Macros>(Macros{{L"as",L"Hello \U0001F600"}});
    p.apply(RememberE, false);
    CHECK(!p.enabled && !p.forced && p.macro(L"AS"));
    p.apply(Automatic, game(L"cs2.exe",L""));
    CHECK(p.excluded && !p.macro(L"as"));
    p.apply(ForceV, true);
    CHECK(!p.excluded && p.enabled && p.forced);
    p.apply(Exclude, false);
    CHECK(p.excluded && !p.macro(L"as"));
    CHECK(game(L"example.exe",L"c:\\steamapps\\common\\example\\example.exe"));
    CHECK(!game(L"example.exe",L"c:\\office\\example.exe"));
    CHECK(validMacro(L"tm1", L"\U0001F600"));
    CHECK(!validMacro(L"two words",L"value"));
    CHECK(!validMacro(L"abc",std::wstring(1025,L'x')));
    CHECK(validChord(Preferences::defaultToggle));
    CHECK(!validChord('A'));
    CHECK(Preferences::decode(0x56530101UL).enabled == false);
    CHECK(Preferences::decode(0x56540000UL).autoUpdate);
    for (DWORD bits : {0UL, 128UL, 256UL, 384UL}) {
        auto saved = Preferences::decode(0x56540000UL | bits);
        CHECK(saved.writable && saved.spelling == (bits == 0));
        CHECK(saved.flags() == (bits ? SK_NO_SPELL | SK_NO_RESTORE : 0));
        CHECK(saved.encode() == (bits ? 0x56540180UL : 0x56540000UL));
        saved.spelling = !saved.spelling;
        CHECK(saved.encode() == (bits ? 0x56540000UL : 0x56540180UL));
        CHECK(saved.flags() == (bits ? 0 : SK_NO_SPELL | SK_NO_RESTORE));
    }
    p.autoUpdate=false;
    CHECK(!Preferences::decode(p.encode()).autoUpdate);
    for (unsigned method = 0; method < 4; ++method) {
        p.method = static_cast<uint8_t>(method);
        p.spelling = p.freeTone = false;
        p.fjwz = p.resume = true;
        auto saved = Preferences::decode(p.encode());
        const unsigned variant = method == 2 ? SK_SIMPLE1 : method == 3 ? SK_SIMPLE2 : 0;
        CHECK(saved.flags() == (variant | SK_NO_SPELL | SK_NO_RESTORE | SK_STRICT | SK_FJWZ));
        CHECK(saved.flags() == p.flags() && saved.method == p.method &&
              saved.games && saved.remember && saved.macros && saved.macrosOff && saved.resume);
        CHECK(saved.coreMethod() == (method == 1 ? SK_VNI : SK_TELEX));
    }
#endif
}

static void settingsFormats() {
    Macros entries;
    size_t line=0;
    CHECK(parseMacros(L"\ufeff; DO NOT DELETE\r\n[Macros]\n# comment\r\nABC:one\n"
                      L"abc=two\r\n\tVN\tVi\u1ec7t Nam\r\nstr:line\\npath\\\\end:ok",
                      entries,line));
    CHECK(entries.size()==3 && entries.at(L"abc")==L"two");
    CHECK(entries.at(L"vn")==L"Vi\u1ec7t Nam" && entries.at(L"str")==L"line\npath\\end:ok");
    Macros copy;
    CHECK(parseMacros(exportMacros(entries),copy,line) && copy==entries);
    CHECK(!parseMacros(L"ok:one\nbad:",copy,line) && line==2 && copy==entries);
    CHECK(!parseMacros(L"bad!key:stuff",copy,line));
    CHECK(!parseMacros(L"; comments only",copy,line));
    CHECK(!validMacro(L"test",std::wstring(1,static_cast<wchar_t>(0xd800))));
    CHECK(validMacro(L"ok",std::wstring(1022,L'x')+L"\U0001f600"));
    CHECK(!validMacro(L"no",std::wstring(1023,L'x')+L"\U0001f600"));
    CHECK(game(L"example.exe",L"c:\\steamapps\\common\\example\\example.exe"));
    CHECK(game(L"z-win64-shipping.exe",{}));
    CHECK(!game(L"code.exe",L"c:\\steamapps\\common\\example\\example.exe"));
    CHECK(versionStatus("v0.7.0")==UpdateStatus::NewVersion);
    CHECK(versionStatus("0.6.1")==UpdateStatus::Current);
    CHECK(versionStatus("0.4.20")==UpdateStatus::Current);
    CHECK(versionStatus("0.5.1-dev")==UpdateStatus::Unavailable);
    CHECK(versionStatus("")==UpdateStatus::Unavailable);
    CHECK(versionStatus("v")==UpdateStatus::Unavailable);
}

int main() {
    settingsFormats();
    checkRangeOwnership();
    inputPolicies();
    for (auto method : {uint8_t{SK_TELEX}, uint8_t{SK_VNI}}) {
        const bool telex = method == SK_TELEX;
        const std::u32string raw = telex ? U"bafc" : U"ba2c";
        for (char32_t boundary : std::u32string(U" ,!\t\r")) {
            Editor editor(method);
            for (auto c : raw) CHECK(editor.key(c) == SK_EDIT);
            CHECK(editor.text == U"b\u00e0c");
            CHECK(editor.key(boundary) == SK_EDIT_COMMIT);
            CHECK(editor.text == raw + boundary && !editor.state.length);
            CHECK(editor.key(U'a') == SK_EDIT);
            CHECK(editor.key(telex ? U's' : U'1') == SK_EDIT);
            CHECK(editor.key(U' ') == SK_COMMIT);
            CHECK(editor.text == raw + boundary + U"\u00e1 ");
        }

        for (auto modern : {uint8_t{0}, uint8_t{1}}) {
            Editor style(method, modern);
            const std::u32string keys = telex ? U"Hoaf" : U"Hoa2";
            for (auto c : keys) CHECK(style.key(c)==SK_EDIT);
            CHECK(style.text==(modern ? U"Ho\u00e0" : U"H\u00f2a"));
            sk_transition dropped{};
            CHECK(preview(style.state,0,dropped));
            CHECK(dropped.next.modern==modern && dropped.next.method==method);
            CHECK(style.key(U' ')==SK_COMMIT);
            CHECK(style.state.modern==modern);
        }

        // Fill the history with alternating tones while keeping a short mark.
        Editor overflow(method);
        std::u32string full = U"ba";
        for (int i = 0; i < 14; ++i) full += telex ? U"fs" : U"21";
        full += telex ? U"fc" : U"2c";
        CHECK(full.size() == SK_CAPACITY);
        for (auto c : full) CHECK(overflow.key(c) == SK_EDIT);
        CHECK(overflow.text == U"b\u00e0c");
        CHECK(overflow.key(U'x') == SK_EDIT_COMMIT);
        CHECK(overflow.key(U'a') == SK_PASS);
        CHECK(overflow.key(U' ') == SK_PASS);
        CHECK(overflow.text == full + U"xa ");
        CHECK(overflow.key(U'a') == SK_EDIT);
    }
    return 0;
}
