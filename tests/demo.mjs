// Test the standalone file's actual embedded module, with no WASI or DOM.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
const page = readFileSync('build/demo/SKey.html', 'utf8');
const script = page.match(/<script>([\s\S]+?)<\/script>/)[1];
new Function(script); // Check syntax, do not execute browser code in Node.
const bytes = Buffer.from(script.match(/atob\('([A-Za-z0-9+/=]+)'\)/)[1], 'base64');
const {module, instance} = await WebAssembly.instantiate(bytes);
assert.deepEqual(WebAssembly.Module.imports(module), []);
const e = instance.exports;
function render(mode, input, modern = false, mask = 0) {
  e.reset(mode, Number(modern), mask);
  let text = '', active = '';
  for (const c of input) {
    const action = e.step(c.codePointAt(0));
    const next = Array.from({length: e.len()}, (_, i) => String.fromCodePoint(e.at(i))).join('');
    if (action === 1 || action === 3) {
      assert.ok(e.erased() <= active.length && e.added() <= 32);
      const inserted = Array.from({length: e.added()}, (_, i) => String.fromCodePoint(e.inserted(i))).join('');
      active = active.slice(0, active.length - e.erased()) + inserted;
    }
    if (action === 1) {
      assert.equal(active, next);
    } else {
      if (action !== 3) assert.equal(action, active.length ? 2 : 0);
      assert.equal(next, '');
      text += active + c;
      active = '';
    }
  }
  return text + active;
}
for (const [telex, vni, expected] of [
  ['tieengs', 'tie61ng', 'tiếng'], ['search ', 'search ', 'search '], ['Vieejt', 'Vie65t', 'Việt'],
  ['dduowngf', 'd9uo72ng', 'đường'], ['iaw\b', 'ia7\b', 'ia'],
  ['truowngfq\b', 'truo7ng2q\b', 'trường'],
  ['as\u001b', 'as', 'as'], ['gisaf🚀qusa', 'gi1a2🚀qu1a', 'già🚀quá'],
]) {
  assert.equal(render(0, telex), expected);
  assert.equal(render(1, vni), expected);
}
assert.equal(render(1, 'a1\u001b'), 'a1');
assert.equal(render(0, 'text texxt wwe dddo '), 'text text we do ');
assert.equal(render(0, 'text texxt wwe dddo ', false, 4 | 8), 'tẽt text we do ');
assert.equal(render(0, 'bafc! bafcs!'), 'bafc! bác!');
assert.equal(render(1, 'ba2c! ba2c1!'), 'ba2c! bác!');
assert.equal(render(0, 'tooo toool rooof! dooors xooongs '), 'too tool roof! doors xoóng ');
assert.equal(render(0, 'rooof roooff mooons cooocs ', false, 4 | 8), 'roof roof moons coóc ');
const keys = 'aawweeeioousfrxjzddAIOUqugntmhpc0123456789aou\b\u001b .,\n';
let seed = 15987;
for (const mode of [0, 1]) for (const modern of [false, true]) {
  let input = '';
  for (let i = 0; i < 50000; ++i) {
    seed ^= seed << 13;
    seed ^= seed >>> 17;
    seed ^= seed << 5;
    input += keys[(seed >>> 0) % keys.length];
  }
  input += ' '; // flush the pending word on both paths
  const result = spawnSync(process.argv[2] || 'build/release/skey-cli',
    [mode ? '--vni' : '--telex', ...(modern ? ['--modern'] : [])], {input, encoding: 'utf8'});
  assert.equal(result.status, 0, result.stderr);
  assert.ok(render(mode, input, modern) === result.stdout, 'Wasm vs native output diverged');
}
// All 64 valid input policies with both placements. Do not alter the
// historical default corpus above. Include mixed case, undo and boundaries.
for (const variant of ['--telex','--simple1','--simple2','--vni']) {
  const mode = Number(variant === '--vni');
  const simple = variant === '--simple1' ? 1 : variant === '--simple2' ? 2 : 0;
  for (let bits = 0; bits < 16; ++bits) for (const modern of [false, true]) {
    let input = 'w tw tws thw uw was fas ban1 bans bafc, Hoaf Hoa2 test ';
    for (let i = 0; i < 1024; ++i) {
      seed ^= seed << 13;
      seed ^= seed >>> 17;
      seed ^= seed << 5;
      input += keys[(seed >>> 0) % keys.length];
    }
    input += ' ';
    const flags = ['--no-spell','--no-restore','--strict','--fjwz'].filter((_,i) => bits & (1 << i));
    if (modern) flags.push('--modern');
    const result = spawnSync(process.argv[2] || 'build/release/skey-cli',
      [variant, ...flags], {input, encoding:'utf8'});
    assert.equal(result.status, 0, result.stderr);
    assert.equal(render(mode, input, modern, simple | (bits << 2)), result.stdout,
      'Wasm parity failed ' + [variant,...flags].join(' '));
  }
}
console.log('Wasm fixtures, 200,000 baseline keys and 128 policy/style combinations vs native CLI passed');
