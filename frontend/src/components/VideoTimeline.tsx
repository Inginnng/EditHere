import { useEffect, useRef, useState } from 'react';
import { desktopRpc, subscribeDesktopEvents } from '../bridge/desktopBridge';
import type { GalleryPage, VideoState } from '../bridge/types';
import { useI18n } from '../i18n';
import { isBlockTransformed } from '../utils/workspaceGeometry';
import { OpenFolderIcon, PauseIcon, PlayIcon } from './AppIcons';

function timestamp(ms: number) {
  const pad = (n: number, width = 2) => String(Math.floor(n)).padStart(width, '0');
  const hours = Math.floor(ms / 3600000);
  return (hours ? pad(hours) + ':' : '') + pad(ms / 60000 % 60) + ':' + pad(ms / 1000 % 60) + '.' + pad(ms % 1000, 3);
}

function marked(page: GalleryPage) {
  return Boolean(page.annotations.length || page.embeddedImages?.length || page.blocks.some(isBlockTransformed)
    || page.brushStrokes?.length || page.mosaics?.length);
}

interface Props {
  video: VideoState;
  active: GalleryPage;
  pages: GalleryPage[];
  busy: boolean;
  onSelect: (id: string, discardPreviewId?: string) => void;
  onToast: (message: string) => void;
  onPending: (pending: boolean) => void;
}

export default function VideoTimeline({ video, active, pages, busy, onSelect, onToast, onPending }: Props) {
  const t = useI18n();
  const [live, setLive] = useState<{ url: string; positionMs: number } | null>(null);
  const [drag, setDrag] = useState<number | null>(null);
  const dragging = useRef(false);
  const pending = useRef(false);
  const marks = pages.filter(marked);
  const { playing, seeking, available, durationMs, generation } = video;
  const current = drag ?? (playing && live ? live.positionMs : video.positionMs);
  const canSeek = available && durationMs > 0 && !seeking;

  // Playback updates repaint only this component. The editable canvas always
  // holds lossless paused pixels and never consumes a compressed preview.
  useEffect(() => {
    setLive(null);
    if (!playing) return;
    return subscribeDesktopEvents((event, data) => {
      if (event === 'video.preview' && data.generation === generation &&
          typeof data.url === 'string' && typeof data.positionMs === 'number')
        setLive({ url: data.url, positionMs: data.positionMs });
    });
  }, [generation, playing]);

  const send = async (action: 'play' | 'pause' | 'seek' | 'relocate', positionMs?: number) => {
    if (pending.current) return;
    pending.current = true;
    onPending(true);
    try {
      await desktopRpc('video.transport', {
        generation, pageId: active.id, action, positionMs, discardPreview: !marked(active),
      }, action === 'relocate' ? 0 : 15000);
    } catch (error) {
      onToast(error instanceof Error ? error.message : t('video.failed'));
    } finally {
      pending.current = false;
      onPending(false);
    }
  };
  const seek = (ms: number) => void send('seek', Math.max(0, Math.min(durationMs, Math.round(ms))));
  const label = playing ? t('workspace.pause') : t('workspace.play');
  const jump = (id: string) => {
    if (!id || pending.current || seeking) return;
    setDrag(null);
    onSelect(id, marked(active) ? undefined : active.id);
  };

  return (
    <>
      {(playing || seeking) && (
        <button className="video-surface" onClick={() => playing && void send('pause')} aria-label={t('workspace.pause')}>
          {playing && live ? <img src={live.url} draggable={false} alt="" /> : <span>{t('video.loading')}</span>}
        </button>
      )}
      <div className="video-timeline-bar" role="group" aria-label={t('workspace.videoTimeline')}>
        <div className="video-transport">
          <button className="icon-button video-play" aria-label={label} title={label} disabled={!available || seeking}
            onClick={() => void send(playing ? 'pause' : 'play')}>
            {playing ? <PauseIcon size={15} /> : <PlayIcon size={15} />}
          </button>
          <button className="button ghost sm" disabled={!canSeek} aria-label={t('video.back')}
            onClick={() => seek(current - 1000)}>−1s</button>
          <div className="video-scrubber">
            <input type="range" aria-label={t('workspace.videoTimeline')} aria-valuetext={timestamp(current)}
              min={0} max={durationMs || 1} step={1} value={Math.min(current, durationMs)} disabled={!canSeek}
              onPointerDown={(event) => {
                dragging.current = true;
                event.currentTarget.setPointerCapture(event.pointerId);
              }}
              onChange={(event) => {
                const ms = Number(event.currentTarget.value);
                if (dragging.current) setDrag(ms);
                else seek(ms);
              }}
              onPointerUp={(event) => {
                if (dragging.current) seek(Number(event.currentTarget.value));
                dragging.current = false;
                setDrag(null);
              }}
              onPointerCancel={() => { dragging.current = false; setDrag(null); }}
            />
            {durationMs > 0 && marks.map((page) => {
              const ms = Math.floor(page.timestampUs! / 1000);
              const time = timestamp(ms);
              return <button key={page.id} className="video-frame-marker" title={time} disabled={busy || seeking}
                aria-label={t('video.review', { time })} aria-current={page.id === active.id && !playing}
                style={{ left: Math.min(100, 100 * ms / durationMs) + '%' }} onClick={() => jump(page.id)} />;
            })}
          </div>
          <button className="button ghost sm" disabled={!canSeek} aria-label={t('video.forward')}
            onClick={() => seek(current + 1000)}>+1s</button>
          <code>{timestamp(current)} / {timestamp(durationMs)}</code>
        </div>
        <div className="video-review">
          <span>{t(!available ? 'video.missing' : seeking ? 'video.loading' : playing ? 'video.pauseHint' : 'video.editHint')}</span>
          <select aria-label={t('video.marked', { count: marks.length })} disabled={!marks.length || busy || seeking}
            value={playing || !marked(active) ? '' : active.id}
            onChange={(event) => jump(event.target.value)}>
            <option value="">{t('video.marked', { count: marks.length })}</option>
            {marks.map((page) => <option key={page.id} value={page.id}>
              {timestamp(page.timestampUs! / 1000)} · {t('app.noteCount', { count: page.annotations.length })}
            </option>)}
          </select>
          <button className="button ghost sm" onClick={() => void send('relocate')} disabled={playing || seeking}
            title={t('video.relocate')} aria-label={t('video.relocate')}>
            <OpenFolderIcon size={14} />{t('video.relocate')}
          </button>
        </div>
      </div>
    </>
  );
}
