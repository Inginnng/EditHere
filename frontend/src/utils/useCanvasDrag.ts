import { useCallback, useEffect, useRef, type PointerEvent as ReactPointerEvent } from 'react';
import type { GalleryPage } from '../bridge/types';
import type { CanvasEdit } from './workspaceEdits';

export interface CanvasPointer {
  pageId: string;
  pointerId: number;
  capture: HTMLElement;
}

export function releasePointer({ capture, pointerId }: CanvasPointer) {
  if (capture.hasPointerCapture(pointerId)) capture.releasePointerCapture(pointerId);
}

interface Drag {
  kind: CanvasEdit['kind'] | 'pan' | 'crop';
  move(dx: number, dy: number): void;
  finish(commit: boolean): void;
}

interface CapturedDrag extends CanvasPointer, Pick<Drag, 'kind' | 'finish'> {
  sample(event: PointerEvent): void;
}

// The entire drag uses one coordinate system and one capture owner. An
// interrupted preview never becomes a committed edit, even on a late pointerup.
export function useCanvasDrag() {
  const active = useRef<CapturedDrag | null>(null);

  const begin = (event: ReactPointerEvent<HTMLElement>, page: GalleryPage, drag: Drag, board?: HTMLElement) => {
    if (active.current || !event.isPrimary) return;
    const { currentTarget: capture, pointerId, clientX, clientY } = event;
    const bounds = board?.getBoundingClientRect();
    if (bounds && (!bounds.width || !bounds.height)) return;
    const scaleX = bounds ? page.width / bounds.width : 1;
    const scaleY = bounds ? page.height / bounds.height : 1;
    capture.setPointerCapture(pointerId);
    active.current = {
      kind: drag.kind, pageId: page.id, capture, pointerId, finish: drag.finish,
      sample: (next) => drag.move((next.clientX - clientX) * scaleX, (next.clientY - clientY) * scaleY),
    };
  };

  const finish = useCallback((commit: boolean) => {
    const drag = active.current;
    if (!drag) return false;
    active.current = null;
    releasePointer(drag);
    drag.finish(commit);
    return true;
  }, []);

  useEffect(() => {
    const track = (event: PointerEvent) => {
      const drag = active.current;
      if (!drag || drag.pointerId !== event.pointerId) return;
      if (event.type === 'pointermove' || event.type === 'pointerup') {
        // A fast release can have a new position without a preceding move.
        drag.sample(event);
        if (event.type === 'pointerup') finish(true);
      } else if (event.type !== 'lostpointercapture' || drag.capture === event.target) {
        finish(false);
      }
    };
    const events = ['pointermove', 'pointerup', 'pointercancel', 'lostpointercapture'] as const;
    for (const type of events) window.addEventListener(type, track);
    return () => {
      for (const type of events) window.removeEventListener(type, track);
      if (active.current) releasePointer(active.current);
      active.current = null;
    };
  }, [finish]);

  return { active, begin, finish };
}
