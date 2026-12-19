const assert = require('node:assert/strict');
const path = require('node:path');
const test = require('node:test');
const { buildSync } = require('esbuild');

const result = buildSync({
  entryPoints: [path.resolve(__dirname, '../src/utils/annotationValidation.ts')],
  bundle: true, write: false, platform: 'node', format: 'cjs',
});
const sandbox = { exports: {} };
new Function('exports', 'module', 'require', result.outputFiles[0].text)(sandbox.exports, sandbox, require);
const {
  buildDraftExportSnapshot, collectPreviewIssues, resolveValidationTarget, validationSnapshotMatches,
} = sandbox.exports;

const rect = { x1: 3, y1: 4, x2: 14, y2: 15 };
const region = (id, text, number = 1) => ({ id, text, kind: 'region', number, rect });
const page = (id, annotations) => ({
  id, annotations, width: 100, height: 100, name: id, imageUrl: 'data:image/jpeg;base64,private',
  localPath: 'private.png', media: { bytes: 'private' },
});

test('validation uses UTF-16 lengths and accepts empty movement or image notes', () => {
  const max = String.fromCodePoint(0x1f642).repeat(5000);
  const notes = [
    region('at-limit', max),
    region('over-limit', max + 'x'),
    { ...region('only-a-block', ''), blockId: 'block' },
    { ...region('moved', ''), movement: { source: rect, rect, dx: 0, dy: 0 } },
    { ...region('embed', ''), embeddedImageId: 'logo' },
  ];
  const groups = [{ id: 'at', text: max }, { id: 'over', text: max + 'x' }];
  assert.deepEqual(collectPreviewIssues([{ ...page('one', notes), embeddedImages: [{ id: 'logo' }] }], groups)
    .map(({ reason, actual }) => [reason, actual]), [
    ['text_too_long', 10001], ['empty_text', 0], ['group_note_too_long', 10001],
  ]);
});

test('only native movement cards keep optional text after their visible offset rounds to zero', () => {
  const notes = [
    { ...region('saved-card', ''), movementCard: true, ocrtext: 'Title' },
    { ...region('ordinary-ocr', ''), ocrtext: 'Title' },
    { ...region('ordinary', ' ') },
    { id: 'point', kind: 'point', number: 4, point: { x: 1, y: 1 }, text: '', movementCard: true },
  ];
  assert.deepEqual(collectPreviewIssues([page('one', notes)], []).map(({ noteId, reason }) => [noteId, reason]),
    [['ordinary-ocr', 'empty_text'], ['ordinary', 'empty_text'], ['point', 'empty_text']]);
});

test('identical IDs across pages are valid and a duplicate on the same page resolves by position', () => {
  const pages = [page('one', [region('shared', 'First')]),
    page('two', [region('shared', 'Second', 11), region('shared', 'Third', 27)])];
  const [issue] = collectPreviewIssues(pages, []);
  assert.equal(issue.reason, 'duplicate_id');
  assert.equal(issue.noteNumber, 27);
  assert.deepEqual(resolveValidationTarget(issue, pages, []), { pageId: 'two', index: 1 });
});

test('snapshot matching tolerates a selection update and rejects a change to its annotations', () => {
  const original = { pages: [page('one', [region('id', '')])], groupNotes: [] };
  assert.ok(validationSnapshotMatches(original, { ...original, pages: [{ ...original.pages[0], favorite: true }] }));
  const edited = { ...original, pages: [page('one', [region('id', 'edited')])] };
  assert.equal(validationSnapshotMatches(original, edited), false);
});

test('drafts keep note data and issue locations without serializing page media or stray nested properties', () => {
  const notes = [{
    ...region('id', 'description', 4), ocrtext: 'recognized text',
    rect: { ...rect, media: 'private' },
    movement: { rect, source: rect, dx: 3, dy: 2, path: 'private' },
    parent: { source: rect, confirmed: false },
  }];
  const pages = [page('one', notes), page('two', [region('empty', '')])];
  const groups = [{ id: 'g', number: 1, text: 'Across pages' }];
  const issues = collectPreviewIssues(pages, groups);
  const snapshot = JSON.parse(JSON.stringify(buildDraftExportSnapshot(pages, groups, issues)));
  assert.equal(snapshot.schemaVersion, 'edithere-draft-snapshot-1');
  assert.equal(snapshot.pages.length, 2);
  assert.equal(snapshot.pages[0].annotations[0].ocrtext, 'recognized text');
  assert.deepEqual(snapshot.pages[0].annotations[0].rect, rect);
  assert.deepEqual(snapshot.pages[0].annotations[0].movement, { rect, source: rect, dx: 3, dy: 2 });
  assert.deepEqual(snapshot.groupNotes, groups);
  assert.equal(snapshot.validationIssues[0].pageId, 'one');
  assert.ok(!JSON.stringify(snapshot).includes('private'));
});
