const LOUPE_WIDTH = 132;
const LOUPE_HEIGHT = 150;
const GAP = 16;

type Bounds = Pick<DOMRect, 'left' | 'right' | 'top' | 'bottom'>;

export function placeLoupe(image: Bounds, stage: Bounds, x: number, y: number, inspectorLeft = stage.right) {
  const right = Math.min(stage.right, inspectorLeft);
  const maxLeft = right - LOUPE_WIDTH;
  const maxTop = stage.bottom - LOUPE_HEIGHT;
  if (maxLeft < stage.left || maxTop < stage.top ||
      x < stage.left || x >= right || y < stage.top || y >= stage.bottom) return null;

  const left = Math.min(x + GAP, maxLeft);
  const top = Math.min(y + GAP, maxTop);
  for (const anchor of [image, { left: x, right: x, top: y, bottom: y }]) {
    const spacing = anchor === image ? 6 : GAP;
    const candidates = [
      { left: anchor.right + spacing, top },
      { left: anchor.left - spacing - LOUPE_WIDTH, top },
      { left, top: anchor.bottom + spacing },
      { left, top: anchor.top - spacing - LOUPE_HEIGHT },
    ];
    const panel = candidates.find((p) =>
      p.left >= stage.left && p.left <= maxLeft && p.top >= stage.top && p.top <= maxTop &&
      (p.left >= x + GAP || p.left + LOUPE_WIDTH <= x - GAP ||
        p.top >= y + GAP || p.top + LOUPE_HEIGHT <= y - GAP));
    if (panel) return panel;
  }
  return null;
}
