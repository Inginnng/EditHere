const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const esbuild = require('esbuild');

// placeLoupe is TypeScript with type-only syntax; strip types at load time so
// the pure placement logic can be unit-tested with the repo's node:test setup.
const source = readFileSync(path.resolve(__dirname, '../src/utils/loupePlacement.ts'), 'utf8');
const { code } = esbuild.transformSync(source, { loader: 'ts', format: 'cjs' });
const sandbox = { exports: {} };
new Function('exports', 'module', 'require', code)(sandbox.exports, sandbox, require);
const { placeLoupe } = sandbox.exports;

test('keeps an upward flip below the top of the stage', () => {
  const stage = { left: 0, right: 500, top: 48, bottom: 500 };
  const image = { ...stage, top: 174 };

  assert.deepEqual(placeLoupe(image, stage, 200, 190), { left: 216, top: 206 });
});

test('keeps the loupe clear of the open annotation panel', () => {
  const stage = { left: 40, right: 1000, top: 48, bottom: 650 };
  const image = { left: 100, right: 690, top: 120, bottom: 450 };
  const expected = { left: 568, top: 456 };

  assert.deepEqual(placeLoupe(image, stage, 680, 230), { left: 696, top: 246 });
  assert.deepEqual(placeLoupe(image, { ...stage, right: 700 }, 680, 230), expected);
  assert.deepEqual(placeLoupe(image, stage, 680, 230, 700), expected);
});

test('hides the loupe if the stage is too narrow or too short', () => {
  const stage = { left: 40, right: 300, top: 48, bottom: 350 };
  const narrow = { ...stage, right: stage.left + 131 };
  const short = { ...stage, bottom: stage.top + 149 };

  assert.equal(placeLoupe(narrow, narrow, 100, 100), null);
  assert.equal(placeLoupe(short, short, 100, 100), null);
});
