const assert = require('node:assert/strict');
const path = require('node:path');
const test = require('node:test');
const { buildSync } = require('esbuild');

const bundle = buildSync({
  entryPoints: [path.resolve(__dirname, '../src/bridge/mockBridge.ts')],
  bundle: true, write: false, platform: 'node', format: 'cjs',
});
const sandbox = { exports: {} };
new Function('exports', 'module', 'require', bundle.outputFiles[0].text)(sandbox.exports, sandbox, require);
const { buildFeedbackPayload } = sandbox.exports;

test('feedback retains the project index when only the second page is annotated', () => {
  const home = { id: 'home', name: 'Home', width: 160, height: 120, blocks: [], annotations: [] };
  const settings = { ...home, id: 'settings', name: 'Settings',
    annotations: [{ id: 'note', number: 1, kind: 'global', text: 'Larger text' }] };
  const feedback = buildFeedbackPayload([home, settings], []);
  assert.equal(feedback.schemaVersion, 'image-set-feedback-1');
  assert.deepEqual(feedback.pageIndex.map(p => [p.id, p.annotated]), [['home', false], ['settings', true]]);
  assert.deepEqual(feedback.pages.map(p => [p.id, p.index]), [['settings', 2]]);
  assert.equal(buildFeedbackPayload([settings], []).schemaVersion, 'feedback-minimal-4');
});
