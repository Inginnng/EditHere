import assert from 'node:assert/strict';
import test from 'node:test';
import combine from '../shared/image-combine.mjs';

const image = (naturalWidth, naturalHeight) => ({ naturalWidth, naturalHeight });
const rect = (x, y, width, height) => ({ x, y, width, height });
const sizes = [image(120, 60), image(40, 100)];

test('horizontal and vertical layouts preserve dimensions and align mixed sizes', () => {
  assert.deepEqual(combine.layout(sizes), {
    width: 172, height: 100, rects: [rect(0, 0, 120, 60), rect(132, 0, 40, 100)], scale: 1,
  });
  assert.deepEqual(combine.layout(sizes, { direction: 'vertical', alignment: 'center' }), {
    width: 120, height: 172, rects: [rect(0, 0, 120, 60), rect(40, 72, 40, 100)], scale: 1,
  });
  assert.deepEqual(combine.layout(sizes, { gap: 0, alignment: 'match' }).rects,
    [rect(0, 0, 120, 60), rect(120, 0, 24, 60)]);
  assert.deepEqual(combine.layout(sizes, { direction: 'vertical', gap: 24, alignment: 'match' }).rects,
    [rect(0, 0, 40, 20), rect(0, 44, 40, 100)]);
});

test('grid fills rows in input order and handles empty and single-image input', () => {
  assert.equal(combine.layout([]), null);
  assert.deepEqual(combine.layout([sizes[0]]), {
    width: 120, height: 60, rects: [rect(0, 0, 120, 60)], scale: 1,
  });
  assert.deepEqual(combine.layout([...sizes, image(80, 80)], { direction: 'grid' }), {
    width: 252, height: 212, rects: [rect(0, 0, 120, 60), rect(132, 0, 40, 100), rect(0, 112, 80, 80)], scale: 1,
  });
  assert.throws(() => combine.layout([image(0, 100)]), RangeError);
});

test('combined dimensions honor the side and pixel limits without overlapping images', () => {
  const side = combine.layout([image(25000, 600), image(25000, 600)]);
  const area = combine.layout([image(6000, 5000), image(6000, 5000)]);
  assert.ok(side.width >= 32766 && side.width <= 32767);
  assert.ok(area.width < 32767 && area.width * area.height <= 32000000);
  for (const { width, height, scale, rects: [a, b] } of [side, area]) {
    assert.ok(scale < 1);
    assert.ok(a.width < b.x);
    assert.equal(b.x + b.width, width);
    assert.equal(b.height, height);
    assert.equal(a.height, b.height);
  }
  assert.throws(() => combine.layout([image(32767, 1), image(32767, 1)]), RangeError);
});
