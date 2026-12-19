import { useI18n } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import * as Dialog from '@radix-ui/react-dialog';
import {
  AiSparkleIcon,
  BackIcon,
  CopyTextIcon,
  DocumentIcon,
  ExportFileIcon,
  SettingsIcon,
  SpinnerIcon,
  StopIcon,
  SyncIcon,
} from '../components/AppIcons';
import { desktopRpc, isDesktopWebView } from '../bridge/desktopBridge';
import { SceneArtwork } from '../components/DemoScenes';
import { generateAnalysisText } from '../bridge/mockBridge';
import type { GalleryPage, GroupNote, ProviderConfig } from '../bridge/types';
import {
  type PrepareWorkspaceSnapshot,
  composePageToPng,
  loadBitmapForPage,
} from '../utils/canvasCompose';
import { isBlockTransformed } from '../utils/workspaceGeometry';

import type { ValidationErrorHandler } from '../utils/annotationValidation';

interface AnalysisViewProps {
  prepareWorkspaceSnapshot: PrepareWorkspaceSnapshot;
  captureValidationContext: () => ValidationErrorHandler;
  checkPreviewValidation: () => boolean;
  pages: GalleryPage[];
  groupNotes: GroupNote[];
  provider?: ProviderConfig;
  providers: ProviderConfig[];
  onChangeProvider: (id: string) => void;
  hasDesktopPages: boolean;
  onOpenProviders: () => void;
  onBack: () => void;
  onToast: (message: string) => void;
}

function AnalysisPreview({ page }: { page: GalleryPage }) {
  const t = useI18n();
  const needsComposition = Boolean(page.mosaics?.length || page.brushStrokes?.length || page.embeddedImages?.length ||
    page.blocks.some(isBlockTransformed));
  const [preview, setPreview] = useState<{ page: GalleryPage; url?: string; error?: string } | null>(null);

  useEffect(() => {
    if (!needsComposition) return;
    let cancelled = false;
    const render = async () => {
      const img = await loadBitmapForPage(page);
      if (cancelled) return;
      if (!img) throw new Error(t("workspace.thisCanvasImageCouldnTBeEncoded"));
      const rendered = await composePageToPng(page, img, false);
      if (!rendered.pngBase64) throw new Error(t("workspace.thisCanvasImageCouldnTBeEncoded"));
      if (!cancelled) setPreview({ page, url: rendered.dataUrl });
    };
    void render().catch((error) => {
      if (!cancelled) setPreview({ page, error: error instanceof Error ? error.message : t("workspace.thisCanvasImageCouldnTBeEncoded") });
    });
    return () => { cancelled = true; };
  }, [needsComposition, page, t]);

  if (!needsComposition) return <SceneArtwork sceneId={page.sceneId} imageUrl={page.imageUrl} />;
  // While rendering edits, never expose the source or a preview of the previous page.
  if (preview?.page !== page) return <SpinnerIcon size={17} className="spin" />;
  if (preview.error !== undefined) return <span role="alert">{preview.error || t("workspace.thisCanvasImageCouldnTBeEncoded")}</span>;
  return <img src={preview.url} alt={page.name} />;
}

// Keep cancellation scoped to the operation that this view started, even after remount.
let nextAnalysisRun = 0;

export default function AnalysisView({
  prepareWorkspaceSnapshot,
  pages,
  groupNotes,
  provider,
  providers,
  onChangeProvider,
  hasDesktopPages,
  captureValidationContext,
  checkPreviewValidation,
  onOpenProviders,
  onBack,
  onToast,
}: AnalysisViewProps) {
  const t = useI18n();
  const [selectedPageId, setSelectedPageId] = useState(pages[0]?.id ?? 'home');
  const [draft, setOutput] = useState<string | null>(null);
  const output = draft ?? generateAnalysisText(pages, groupNotes, t);
  const [busy, setBusy] = useState(false);
  const [extraInstructions, setExtraInstructions] = useState('');
  const [prompt, setPrompt] = useState<{ text: string; defaults: string } | null>(null);
  const [savingPrompt, setSavingPrompt] = useState(false);
  const providerName = provider?.name ?? '';
  const usesApi = isDesktopWebView() && hasDesktopPages;

  useEffect(() => setExtraInstructions(provider?.note ?? ''), [provider?.id, provider?.note]);

  const openPrompt = async () => {
    try {
      const state = await desktopRpc<{ systemPrompt: string; defaultSystemPrompt: string }>('ai.getState');
      setPrompt({ text: state.systemPrompt || state.defaultSystemPrompt, defaults: state.defaultSystemPrompt });
    } catch (err) {
      onToast(err instanceof Error ? err.message : t("app.couldNotSaveProviderSettings"));
    }
  };

  const savePrompt = async () => {
    if (!prompt) return;
    setSavingPrompt(true);
    try {
      await desktopRpc('ai.saveProviders', { systemPrompt: prompt.text === prompt.defaults ? '' : prompt.text });
      setPrompt(null);
    } catch (err) {
      onToast(err instanceof Error ? err.message : t("app.couldNotSaveProviderSettings"));
    } finally {
      setSavingPrompt(false);
    }
  };
  const [sourceTab, setSourceTab] = useState<'image' | 'notes'>('image');
  const selectedPage = pages.find((p) => p.id === selectedPageId) ?? pages[0];
  const totalNotes = pages.reduce((sum, p) => sum + p.annotations.length, 0) + groupNotes.length;
  const activeRun = useRef<{ id: number; sent: boolean } | null>(null);

  const stopAnalysis = () => {
    const run = activeRun.current;
    activeRun.current = null;
    if (run?.sent) void desktopRpc('ai.cancel', { runId: run.id }).catch(() => {});
  };
  useEffect(() => stopAnalysis, []);

  const handleAnalyze = async () => {
    if (activeRun.current) {
      stopAnalysis();
      setBusy(false);
      return;
    }

    if (checkPreviewValidation()) return;
    if (!usesApi) {
      setOutput(generateAnalysisText(pages, groupNotes, t));
      onToast(isDesktopWebView()
        ? t("analysis.generatedAChecklistFromLocalAnnotationsFor")
        : t("analysis.revisionChecklistGeneratedFromWorkspaceAnnotations"));
      return;
    }
    if (!provider) {
      onOpenProviders();
      return;
    }

    const handleValidation = captureValidationContext();
    const run = { id: ++nextAnalysisRun, sent: false };
    activeRun.current = run;
    setBusy(true);
    try {
      const payload = await prepareWorkspaceSnapshot();
      // Stopping while rendering a large page must also prevent the request from being sent.
      if (activeRun.current !== run) return;
      run.sent = true;
      const res = await desktopRpc<{ text?: string; inputTokens?: number; outputTokens?: number }>(
        'ai.analyze', { runId: run.id, providerId: provider.id, extraInstructions, payload }, 180000
      );
      if (activeRun.current !== run) return;
      if (res?.text) setOutput(res.text);
      const tokHint = res?.inputTokens || res?.outputTokens
        ? t("analysis.tokenCounts", { input: res.inputTokens ?? 0, output: res.outputTokens ?? 0 })
        : '';
      onToast(t("analysis.complete", { provider: providerName, tokens: tokHint }));
    } catch (err) {
      if (activeRun.current === run && !handleValidation(err))
        onToast(err instanceof Error ? err.message : t("analysis.aiAnalysisFailedCheckTheModelSettings"));
    } finally {
      if (activeRun.current === run) {
        activeRun.current = null;
        setBusy(false);
      }
    }
  };

  const copyText = async () => {
    try {
      if (isDesktopWebView()) {
        await desktopRpc('clipboard.copyText', { text: output });
      } else {
        await navigator.clipboard.writeText(output);
      }
      onToast(t("analysis.revisionChecklistCopiedAsPlainText"));
    } catch {
      onToast(t("analysis.clipboardAccessIsRestrictedCopyTheText"));
    }
  };

  const exportMarkdown = async () => {
    if (isDesktopWebView()) {
      try {
        const res = await desktopRpc<{ saved?: boolean }>('file.saveText', {
          defaultName: t("analysis.edithereRevisionChecklistMd"),
          text: output,
        }, 0);
        if (res.saved) onToast(t("analysis.exportedTheEdithereRevisionChecklist"));
      } catch (err) {
        onToast(err instanceof Error ? err.message : t("workspace.exportFailed"));
      }
      return;
    }
    const url = URL.createObjectURL(new Blob([output], { type: 'text/markdown;charset=utf-8' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = t("analysis.edithereRevisionChecklistMd");
    a.click();
    URL.revokeObjectURL(url);
    onToast(t("analysis.exportedTheEdithereRevisionChecklist"));
  };

  return (
    <div className="page-container">
      <div className="page-heading">
        <div>
          <h1>{t("app.aiAnalysis")}</h1>
        </div>
        <button className="button secondary sm" onClick={onBack}>
          <BackIcon size={14} />{t("settings.backToWorkspace")}</button>
      </div>

      <div className="analysis-layout">
        <section className="analysis-card">
          <div className="card-head">
            <h2>{t("analysis.inputContext")}</h2>
            <span className="badge neutral">{t("app.noteCount", { count: totalNotes })}</span>
          </div>

          <div style={{ display: 'flex', flexWrap: 'wrap', gap: 6, padding: '10px 14px', borderBottom: '1px solid var(--line)' }}>
            {pages.map((p) => (
              <button
                key={p.id}
                className={`button sm ${p.id === selectedPage.id ? 'primary' : 'secondary'}`}
                onClick={() => setSelectedPageId(p.id)}
              >
                {p.name} ({p.annotations.length})
              </button>
            ))}
          </div>

          <div className="analysis-source-tabs">
            <button
              className={`analysis-source-tab ${sourceTab === 'image' ? 'active' : ''}`}
              onClick={() => setSourceTab('image')}
            >{t("analysis.imagePreview")}</button>
            <button
              className={`analysis-source-tab ${sourceTab === 'notes' ? 'active' : ''}`}
              onClick={() => setSourceTab('notes')}
            >{t("analysis.pageNotes", { count: selectedPage.annotations.length })}
            </button>
          </div>

          {sourceTab === 'image' ? (
            <div className="analysis-preview-box">
              <AnalysisPreview page={selectedPage} />
            </div>
          ) : (
            <div style={{ padding: 14, display: 'flex', flexDirection: 'column', gap: 10, minHeight: 185 }}>
              {selectedPage.annotations.length === 0 ? (
                <p style={{ margin: 0, color: 'var(--muted)', fontSize: 12 }}>{t("workspace.thisPageHasNoAnnotationsYet")}</p>
              ) : (
                selectedPage.annotations.map((n) => (
                  <div key={n.id} style={{ display: 'flex', gap: 8, fontSize: 12, lineHeight: 1.55 }}>
                    <span className="badge accent">{n.number}</span>
                    <span>{n.text || t("analysis.layoutAdjustmentOnly")}</span>
                  </div>
                ))
              )}
            </div>
          )}

          <div style={{ margin: '0 14px 14px', paddingTop: 12, borderTop: '1px solid var(--line)', display: 'flex', flexDirection: 'column', gap: 10 }}>
            <div style={{ display: 'flex', alignItems: 'center', gap: 8, color: 'var(--muted)', fontSize: 12 }}>
              <DocumentIcon size={15} />
              <span>{selectedPage.name} · {selectedPage.width}×{selectedPage.height}</span>
            </div>
            <button
              className="button secondary"
              style={{ justifyContent: 'space-between', width: '100%' }}
              onClick={onOpenProviders}
            >
              <span>{provider ? t("analysis.analysisModel", { provider: providerName }) : t("analysis.configureApi")}</span>
              <SettingsIcon size={14} />
            </button>
            {usesApi && providers.length > 1 && (
              <select className="button secondary" aria-label={t("analysis.selectProvider")}
                disabled={busy} value={provider?.id ?? ''} onChange={(event) => onChangeProvider(event.target.value)}>
                {providers.map((item) => <option key={item.id} value={item.id}>{item.name} · {item.model}</option>)}
              </select>
            )}
            {usesApi && <button className="button secondary" disabled={busy} onClick={() => void openPrompt()}>
              {t("analysis.systemPrompt")}
            </button>}
          </div>
        </section>

        <section className="analysis-card" style={{ position: 'relative' }}>
          <div className="card-head">
            <h2>{t("analysis.revisionChecklist")}</h2>
            <span className="badge success">{t("analysis.editableSyncedWithWorkspace")}</span>
          </div>

          {usesApi && <input className="button secondary" disabled={busy} value={extraInstructions}
            maxLength={10000} aria-label={t("analysis.extraInstructions")} placeholder={t("analysis.extraInstructions")}
            onChange={(event) => setExtraInstructions(event.target.value)} />}
          <textarea
            className="analysis-textarea"
            aria-label={t("analysis.editableRevisionChecklist")}
            spellCheck={false}
            value={output}
            onChange={(e) => setOutput(e.target.value)}
          />

          {busy && (
            <div
              style={{
                position: 'absolute',
                inset: '45px 0 42px',
                display: 'flex',
                alignItems: 'center',
                justifyContent: 'center',
                gap: 8,
                background: 'var(--surface-elevated)',
                backdropFilter: 'blur(8px)',
                color: 'var(--accent)',
              }}
            >
              <SpinnerIcon size={17} className="spin" />
              <span>{t("analysis.analyzing", { provider: providerName })}</span>
            </div>
          )}

          <div className="card-foot">
            <span>{t("analysis.characterCount", { count: output.replace(/\s/g, '').length })}</span>
            <div style={{ display: 'flex', gap: 8 }}>
              <button className="button ghost sm" onClick={() => setOutput(null)}>
                <SyncIcon size={14} />{t("analysis.syncFromWorkspace")}</button>
              <button className="button ghost sm" onClick={() => void exportMarkdown()}>
                <ExportFileIcon size={14} />{t("analysis.exportMd")}</button>
            </div>
          </div>
        </section>
      </div>

      <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'flex-end', marginTop: 16, gap: 8, flexWrap: 'wrap' }}>
        <button className="button secondary" onClick={() => void handleAnalyze()}>
          {busy ? <StopIcon size={14} /> : <AiSparkleIcon size={14} />}
          {busy ? t("analysis.stopAnalysis") : usesApi
            ? t(provider ? "analysis.runAiAnalysisAgain" : "analysis.configureApi") : t("analysis.generateChecklistLocally")}
        </button>
        <button className="button primary" onClick={() => void copyText()}>
          <CopyTextIcon size={14} />{t("analysis.copyRevisionChecklist")}</button>
      </div>
      <Dialog.Root open={Boolean(prompt)} onOpenChange={(open) => { if (!open && !savingPrompt) setPrompt(null); }}>
        <Dialog.Portal>
          <Dialog.Overlay className="dialog-overlay" />
          <Dialog.Content className="dialog-content" aria-describedby={undefined}>
            <Dialog.Title className="dialog-title">{t("analysis.systemPrompt")}</Dialog.Title>
            <textarea rows={12} className="note-textarea" aria-label={t("analysis.systemPrompt")}
              value={prompt?.text ?? ''} onChange={(event) => {
                const text = event.target.value;
                setPrompt((previous) => previous && { ...previous, text });
              }} />
            <div className="gallery-dialog-actions">
              <button className="button secondary" disabled={savingPrompt}
                onClick={() => setPrompt((previous) => previous && { ...previous, text: previous.defaults })}>
                {t("analysis.resetSystemPrompt")}</button>
              <Dialog.Close className="button secondary" disabled={savingPrompt}>{t("app.cancel")}</Dialog.Close>
              <button className="button primary" disabled={savingPrompt} onClick={() => void savePrompt()}>
                {t("analysis.saveSystemPrompt")}</button>
            </div>
          </Dialog.Content>
        </Dialog.Portal>
      </Dialog.Root>
    </div>
  );
}
