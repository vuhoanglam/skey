import {loadPage, Element} from './dom.mjs';
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';

const html = readFileSync('build/demo/SKey.html', 'utf8');
assert.doesNotMatch(html, /window\.open\(|fetch\(/);
assert.match(html, /SKey 0\.6\.1/);
const home = html.match(/<section id="home">([\s\S]*?)<\/section>/)[1];
assert.doesNotMatch(home, /textarea|Bảng phím|Gõ thử/);
assert.match(home, /Hòa/);
assert.match(home, /Hoà/);

const media = new Element();
media.matches = true;
let saved = 'invalid JSON';
const env = {
  localStorage: {
    getItem() { return saved; },
    setItem(name, data) {
      assert.equal(name, 'skey.settings');
      assert.deepEqual(Object.keys(JSON.parse(data)).sort(), ['autoRestore','enabled','fjwz','freeTone','method','modern','restore','simple','spell','theme']);
      saved = data;
    }
  },
  navigator: {platform:'Win32'},
  window: {matchMedia:() => media}
};
const {nodes:n, document, type, box} = await loadPage('SKey', env);
function enter() {
  n.more.onclick();
  n.tryTyping.onclick();
  assert.equal(n.typing.hidden, false);
  assert.equal(n.home.hidden, true);
}
function leave() {
  n.back.onclick();
  assert.equal(n.preferences.hidden, false);
  n.back.onclick();
  assert.equal(n.home.hidden, false);
}
assert.equal(document.documentElement.dataset.theme, 'dark');
media.matches = false;
media.handlers.change();
assert.equal(document.documentElement.dataset.theme, 'light');
assert.equal(n.modifier.textContent, 'Win');
n.shortcut.onclick();
assert.equal(n.keyboardHelp.hidden, false);
n.back.onclick();
enter();
type('Tooi yeeu tieengs Vieetj!');
assert.equal(box.value, 'Tôi yêu tiếng Việt!');
n.example.onclick();
assert.equal(box.value, 'Tôi yêu tiếng Việt! tiếng Việt');
n.clear.onclick();
type('bafc, bafc');
box.handlers.blur();
assert.equal(box.value, 'bafc, bafc');
type(' gif');
type(['Escape']);
document.handlers.keydown({key:'Escape',defaultPrevented:true});
assert.equal(n.typing.hidden, false);
assert.equal(box.value, 'bafc, bafc gif');
n.back.onclick();
n.restore.onclick();
n.dark.onclick();
n.back.onclick();
assert.equal(document.documentElement.dataset.theme, 'dark');
enter();
n.clear.onclick();
type('gif');
box.handlers.keydown({key:'Escape',preventDefault(){assert.fail('Esc should pass through');}});
assert.equal(box.value, 'gì');
leave();
n.enabled.onclick();
enter();
type(' tieengs');
assert.equal(box.value, 'gì tieengs');
leave();
n.enabled.onclick();
enter();
n.clear.onclick();
type('b'.repeat(32) + 'as as');
assert.equal(box.value, 'b'.repeat(32) + 'as á');
leave();
for (const mode of [n.telex, n.vni]) {
  mode.onclick();
  for (const style of [n.classic, n.modern]) {
    style.onclick();
    enter();
    n.clear.onclick();
    type(mode === n.telex ? 'Hoaf khoer thuyr hoafn quys' : 'Hoa2 khoe3 thuy3 hoa2n quy1');
    assert.equal(box.value, style === n.modern ? 'Hoà khoẻ thuỷ hoàn quý' : 'Hòa khỏe thủy hoàn quý');
    leave();
  }
  enter();
  n.clear.onclick();
  n.example.onclick();
  assert.equal(box.value,'tiếng Việt');
  n.back.onclick();
  n.reference.onclick();
  assert.equal(n.guide.children.length, 14);
  for (const button of n.guide.children.slice()) {
    const before = box.value;
    button.onclick();
    assert.equal(n.typing.hidden, false);
    assert.equal(box.value, before + ' ' + button.children[1].textContent);
    n.back.onclick();
    n.reference.onclick();
  }
  leave();
}
assert.deepEqual(JSON.parse(saved), {enabled:true,method:1,modern:true,restore:false,theme:'dark',simple:0,spell:true,autoRestore:true,freeTone:true,fjwz:false});
const reopened = await loadPage('SKey', env);
assert.equal(reopened.box.value, '');
assert.equal(reopened.nodes.modern['aria-pressed'], 'true');
assert.equal(reopened.nodes.vni['aria-pressed'], 'true');
assert.equal(reopened.nodes.restore['aria-checked'], 'false');
assert.equal(reopened.document.documentElement.dataset.theme, 'dark');
saved = '{"enabled":true,"method":1,"restore":false,"theme":"light"}';
const legacy = await loadPage('SKey', env);
assert.equal(legacy.nodes.classic['aria-pressed'], 'true');
assert.equal(legacy.nodes.vni['aria-pressed'], 'true');
const noStorage = await loadPage('SKey', {window:env.window});
noStorage.nodes.vni.onclick();
noStorage.nodes.more.onclick();
noStorage.nodes.tryTyping.onclick();
noStorage.type('a1');
assert.equal(noStorage.box.value, 'á');
assert.equal(legacy.nodes.spell['aria-checked'], 'true');
assert.equal(legacy.nodes.standard['aria-pressed'], 'true');
function changeRules(...names) {
  n.more.onclick();
  n.advanced.onclick();
  assert.equal(n.rulesSheet.hidden, false);
  for (const name of names) n[name].onclick();
  n.back.onclick();
  n.back.onclick();
}
function expect(input, output) {
  enter();
  n.clear.onclick();
  type(input);
  assert.equal(box.value, output);
  leave();
}
n.telex.onclick();
changeRules('simple1');
expect('w tw uw ', 'w tw ư ');
changeRules('simple2', 'freeTone');
expect('w tw bans basn ', 'w tư bans bán ');
enter();
n.clear.onclick();
n.example.onclick();
assert.equal(box.value, 'tiếng Việt');
leave();
changeRules('freeTone','autoRestore');
expect('bafc,', 'bàc,');
changeRules('autoRestore','spell');
assert.equal(n.autoRestore.disabled, true);
expect('fas bafc,', 'fá bàc,');
changeRules('spell','fjwz');
assert.equal(n.autoRestore.disabled, false);
expect('fas jas was zas ', 'fá já wá zá ');
n.vni.onclick();
expect('fa1 ja1 wa1 za1 ', 'fá já wá zá ');
const custom = await loadPage('SKey',env);
assert.equal(custom.nodes.simple2['aria-pressed'], 'true');
assert.equal(custom.nodes.fjwz['aria-checked'], 'true');
assert.equal(custom.nodes.vni['aria-pressed'], 'true');
assert.equal(custom.box.value, '');
console.log('Settings passed variant switching, rule masks, 28 references, navigation, migration and offline checks');
