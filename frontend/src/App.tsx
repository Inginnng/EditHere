import { createTranslator, I18nProvider, LANGUAGE_LABEL_KEYS, resolveLocale } from './i18n';
import { canHandleShortcut, createShortcutMatcher, TEXT_INPUT_SELECTOR } from './utils/shortcuts';
import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react';
import {
  CaptureIcon,
  CloseIcon,
  MoonIcon,
  OpenFolderIcon,
  SendIcon,
  SettingsIcon,
  ShieldOkIcon,
  SunIcon,
} from './components/AppIcons';
import {
  desktopRpc,
  isDesktopWebView,
  postMessageWithAdditionalObjects,
  subscribeDesktopEvents,
  DesktopRpcError,
} from './bridge/desktopBridge';
import {
  buildFeedbackPayload,
  createInitialPages,
  createInitialProviders,
  INITIAL_DIAGNOSTICS_INFO,
  initialDoctorSnapshot,
  initialGroupNotes,
  localizePreviewWorkspace,
  initialPreferences,
  INITIAL_SKILLS_STATE,
  previewShellBridge,
  providerPresets,
} from './bridge/mockBridge';
import type {
  DiagnosticsInfo,
  DoctorSnapshot,
  ExplodeBlock,
  GalleryPage,
  GeneralPreferences,
  GroupNote,
  ProviderConfig,
  SettingsTabId,
  SkillSyncActionResult,
  SkillSyncState,
  ThemeMode,
  UpdateCheckResult,
  UpdateProgress,
  ViewId,
} from './bridge/types';
import { attachRedactedPagesToPayload } from './utils/canvasCompose';
import {
  buildDraftExportSnapshot, collectPreviewIssues, parseValidationIssuesFromError,
  resolveValidationTarget, validationMessage, validationSnapshotMatches,
  type ValidationErrorHandler, type ValidationIssue, type ValidationTarget,
} from './utils/annotationValidation';
import { detectImageRegions } from './utils/regionDetector';
import WorkspaceView, { type CanvasHistory, type EmbeddedDropTarget } from './views/WorkspaceView';
import embeddedImages from '../../shared/embedded-images.mjs';
import '../../shared/embedded-images.css';
import AnalysisView from './views/AnalysisView';
import SettingsView from './views/SettingsView';

const VIEW_TITLES = {
  workspace: 'app.workspace',
  analysis: 'app.aiAnalysis',
  settings: 'app.settings',
} as const;

const VIDEO_EXTENSIONS = ['mp4', 'mov', 'm4v', 'webm', 'mkv', 'avi', 'wmv', 'mpg', 'mpeg', 'ogv', 'ts', 'mts', 'm2ts'];

function isVideoFile(file: File): boolean {
  if (file.type.startsWith('video/')) return true;
  const dot = file.name.lastIndexOf('.');
  if (dot === -1) return false;
  return VIDEO_EXTENSIONS.includes(file.name.slice(dot + 1).toLowerCase());
}

function isVideoPath(path: string): boolean {
  const dot = path.lastIndexOf('.');
  if (dot === -1) return false;
  return VIDEO_EXTENSIONS.includes(path.slice(dot + 1).toLowerCase());
}

export default function App() {
  const isDesktop = isDesktopWebView();
  const [browserLocale, setBrowserLocale] = useState(() => navigator.language);
  const [preferences, setPreferences] = useState<GeneralPreferences>(() =>
    initialPreferences(createTranslator(resolveLocale('system', undefined, browserLocale)))
  );
  const locale = resolveLocale(preferences.language, preferences.effectiveLanguage, browserLocale);
  const t = useMemo(() => createTranslator(locale), [locale]);
  const localize = useMemo(() => ({
    t,
    list: new Intl.ListFormat(locale.replace('_', '-')),
  }), [locale, t]);
  const localizeRef = useRef(localize);
  localizeRef.current = localize;
  const previewDefaults = useMemo(() => initialPreferences(t), [t]);
  const [requestedView, setView] = useState<ViewId>('workspace');
  const [settingsTab, setSettingsTab] = useState<SettingsTabId>('general');
  const [agentSessionActive, setAgentSessionActive] = useState(() => !isDesktop);
  const activeAgentSession = useRef(agentSessionActive);
  const [submittingAgent, setSubmittingAgent] = useState(false);
  const agentSubmission = useRef<symbol | null>(null);
  const [toast, setToast] = useState('');
  const toastTimer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);

  const [theme, setTheme] = useState<ThemeMode>(() => {
    try {
      const saved = localStorage.getItem('edithere-b2-theme');
      return saved === 'light' || saved === 'dark' || saved === 'system' ? saved : 'system';
    } catch {
      return 'system';
    }
  });
  const [systemDark, setSystemDark] = useState(() => matchMedia('(prefers-color-scheme: dark)').matches);
  const isDark = theme === 'dark' || (theme === 'system' && systemDark);

  const [workspaceState, setWorkspaceState] = useState(() => ({
    pages: isDesktopWebView() ? [] : createInitialPages(t),
    groupNotes: isDesktopWebView() ? [] : initialGroupNotes(t),
  }));
  const { pages, groupNotes } = workspaceState;
  const canAnalyze = preferences.aiAnalysisEnabled && pages.length > 0;
  const view = requestedView === 'analysis' && !canAnalyze ? 'workspace' : requestedView;
  const [activePageId, setActivePageId] = useState(() => isDesktopWebView() ? '' : 'home');
  const workspaceGeneration = useRef(-1);
  // View changes unmount the editor. Keep its undo history for this workspace only.
  const history = useRef<CanvasHistory>({ undo: [], redo: [] });
  const retainPageHistory = (remaining: GalleryPage[]) => {
    const ids = new Set(remaining.map((page) => page.id));
    for (const stack of [history.current.undo, history.current.redo]) {
      for (let i = stack.length - 1; i >= 0; i--) {
        stack[i] = stack[i].filter((page) => ids.has(page.id));
        if (!stack[i].length) stack.splice(i, 1);
      }
    }
  };
  const workspaceDirty = useRef(false);
  const pendingFavorites = useRef(new Map<string, { favorite: boolean; committed: boolean }>());
  const workspace = useRef(workspaceState);
  const updateWorkspace = (update: (current: typeof workspaceState) => typeof workspaceState) => {
    workspace.current = update(workspace.current);
    setWorkspaceState(workspace.current);
  };
  const setPages = (update: (current: GalleryPage[]) => GalleryPage[]) =>
    updateWorkspace((current) => ({ ...current, pages: update(current.pages) }));
  const setGroupNotes = (update: (current: GroupNote[]) => GroupNote[]) =>
    updateWorkspace((current) => ({ ...current, groupNotes: update(current.groupNotes) }));

  const reportWorkspaceChange = () => {
    if (isDesktopWebView() && !workspaceDirty.current) {
      workspaceDirty.current = true;
      void desktopRpc('workspace.changed', { generation: workspaceGeneration.current }).catch(() => {});
    }
  };

  const prepareWorkspaceSnapshot = async (media?: HTMLElement | null) => {
    const generation = workspaceGeneration.current;
    const snapshot = workspace.current;
    workspaceDirty.current = false;
    const payload = await attachRedactedPagesToPayload(snapshot.pages, snapshot.groupNotes, localizeRef.current.t, media);
    return { ...payload, generation, changedSinceSnapshot: workspaceDirty.current };
  };

  const [updateStatus, setUpdateStatus] = useState<UpdateCheckResult | null>(null);
  const [updateProgress, setUpdateProgress] = useState<UpdateProgress>({ phase: 'idle' });
  const [doctor, setDoctor] = useState<DoctorSnapshot>(() => initialDoctorSnapshot(t));
  const [skillsState, setSkillsState] = useState<SkillSyncState>(INITIAL_SKILLS_STATE);
  const [syncingSkills, setSyncingSkills] = useState(false);
  const [skillBannerDismissed, setSkillBannerDismissed] = useState(false);
  const [diagnosticsInfo, setDiagnosticsInfo] = useState<DiagnosticsInfo>(INITIAL_DIAGNOSTICS_INFO);
  const [desktopConnected, setDesktopConnected] = useState(false);
  const desktopHandshake = useRef<Promise<Record<string, unknown>> | undefined>(undefined);
  const [hasDesktopPages, setHasDesktopPages] = useState(false);

  const [providers, setProviders] = useState<ProviderConfig[]>(() => createInitialProviders(t));
  const [defaultProviderId, setDefaultProviderId] = useState('openai');
  const [backToAnalysis, setBackToAnalysis] = useState(false);
  const previewLanguage = useRef(t);

  useLayoutEffect(() => {
    if (isDesktopWebView() || previewLanguage.current === t) return;
    const previous = previewLanguage.current;
    previewLanguage.current = t;
    updateWorkspace((current) => localizePreviewWorkspace(current, previous, t));
    setProviders((current) => {
      const previousNames = new Map(createInitialProviders(previous).map((provider) => [provider.id, provider.name]));
      const nextNames = new Map(createInitialProviders(t).map((provider) => [provider.id, provider.name]));
      return current.map((provider) => provider.name === previousNames.get(provider.id)
        ? { ...provider, name: nextNames.get(provider.id) ?? provider.name }
        : provider);
    });
  }, [t]);

  useEffect(() => {
    const onLanguageChange = () => setBrowserLocale(navigator.language);
    window.addEventListener('languagechange', onLanguageChange);
    return () => window.removeEventListener('languagechange', onLanguageChange);
  }, []);

  const notify = (msg: string, duration = 3200) => {
    clearTimeout(toastTimer.current);
    setToast(msg);
    toastTimer.current = setTimeout(() => setToast(''), duration);
  };

  useEffect(() => () => clearTimeout(toastTimer.current), []);

  useEffect(() => {
    const media = matchMedia('(prefers-color-scheme: dark)');
    const onChange = () => setSystemDark(media.matches);
    media.addEventListener('change', onChange);
    return () => media.removeEventListener('change', onChange);
  }, []);

  useLayoutEffect(() => {
    document.documentElement.dataset.theme = isDark ? 'dark' : 'light';
  }, [isDark]);

  useEffect(() => {
    try {
      localStorage.setItem('edithere-b2-theme', theme);
    } catch {
      // ignore storage errors
    }
    if (isDesktopWebView() && desktopConnected) {
      void desktopRpc('theme.sync', { isDark }).catch(() => {});
    }
  }, [theme, isDark, desktopConnected]);

  const hydratePreferences = (p: Record<string, unknown>) => {
    if (p.theme === 'light' || p.theme === 'dark' || p.theme === 'system') {
      setTheme(p.theme);
    }
    if (p.doctor && typeof p.doctor === 'object') {
      setDoctor(p.doctor as DoctorSnapshot);
    }
    setPreferences((prev) => ({
      ...prev,
      language:
        p.language === 'system' || p.language === 'zh_CN' || p.language === 'zh_TW' || p.language === 'en'
          ? p.language
          : prev.language,
      effectiveLanguage:
        p.effectiveLanguage === 'zh_CN' || p.effectiveLanguage === 'zh_TW' || p.effectiveLanguage === 'en'
          ? p.effectiveLanguage
          : prev.effectiveLanguage,
      includeCoordinates: typeof p.includeCoordinates === 'boolean' ? p.includeCoordinates : prev.includeCoordinates,
      ocrLanguage:
        p.ocrLanguage === 'system' || p.ocrLanguage === 'zh_CN' || p.ocrLanguage === 'en'
          ? p.ocrLanguage
          : prev.ocrLanguage,
      captureOnStartup:
        typeof p.captureOnStartup === 'boolean' ? p.captureOnStartup : prev.captureOnStartup,
      launchAtLogin: typeof p.launchAtLogin === 'boolean' ? p.launchAtLogin : prev.launchAtLogin,
      launchAtLoginNotice:
        typeof p.launchAtLoginNotice === 'string' ? p.launchAtLoginNotice : prev.launchAtLoginNotice,
      fitImageOnOpen: typeof p.fitImageOnOpen === 'boolean' ? p.fitImageOnOpen : prev.fitImageOnOpen,
      confirmBeforeDiscard:
        typeof p.confirmBeforeDiscard === 'boolean' ? p.confirmBeforeDiscard : prev.confirmBeforeDiscard,
      aiAnalysisEnabled:
        typeof p.aiAnalysisEnabled === 'boolean' ? p.aiAnalysisEnabled : prev.aiAnalysisEnabled,
      defaultTool: typeof p.defaultTool === 'number' ? p.defaultTool : prev.defaultTool,
      traySingleClick: typeof p.traySingleClick === 'string' ? p.traySingleClick : prev.traySingleClick,
      trayDoubleClick: typeof p.trayDoubleClick === 'string' ? p.trayDoubleClick : prev.trayDoubleClick,
      trayActions: Array.isArray(p.trayActions)
        ? (p.trayActions as GeneralPreferences['trayActions'])
        : prev.trayActions,
      includeOcr: typeof p.includeOcr === 'boolean' ? p.includeOcr : prev.includeOcr,
      includeRecognizedText:
        typeof p.includeRecognizedText === 'boolean'
          ? p.includeRecognizedText
          : prev.includeRecognizedText,
      includeWindowTitle:
        typeof p.includeWindowTitle === 'boolean' ? p.includeWindowTitle : prev.includeWindowTitle,
      exportMode:
        p.exportMode === 'embedded' || p.exportMode === 'none' || p.exportMode === 'file'
          ? p.exportMode
          : prev.exportMode,
      workspaceExportAction: p.workspaceExportAction === 'annotated' || p.workspaceExportAction === 'original' ||
        p.workspaceExportAction === 'text' || p.workspaceExportAction === 'project'
        ? p.workspaceExportAction : prev.workspaceExportAction,
      copyJsonTextWithImage:
        typeof p.copyJsonTextWithImage === 'boolean'
          ? p.copyJsonTextWithImage
          : prev.copyJsonTextWithImage,
      captureShadow: typeof p.captureShadow === 'boolean' ? p.captureShadow : prev.captureShadow,
      captureCornerRadius:
        typeof p.captureCornerRadius === 'number' ? p.captureCornerRadius : prev.captureCornerRadius,
      feedbackDir: typeof p.feedbackDir === 'string' ? p.feedbackDir : prev.feedbackDir,
      scrollAxis: p.scrollAxis === 'horizontal' ? 'horizontal' : p.scrollAxis === 'vertical' ? 'vertical' : prev.scrollAxis,
      scrollAutoCrop: typeof p.scrollAutoCrop === 'boolean' ? p.scrollAutoCrop : prev.scrollAutoCrop,
      scrollUltraLong: typeof p.scrollUltraLong === 'boolean' ? p.scrollUltraLong : prev.scrollUltraLong,
      checkUpdatesOnStartup:
        typeof p.checkUpdatesOnStartup === 'boolean'
          ? p.checkUpdatesOnStartup
          : prev.checkUpdatesOnStartup,
      autoSyncSkills:
        typeof p.autoSyncSkills === 'boolean' ? p.autoSyncSkills : prev.autoSyncSkills,
      showInstalledSkillsOnly:
        typeof p.showInstalledSkillsOnly === 'boolean' ? p.showInstalledSkillsOnly : prev.showInstalledSkillsOnly,
      updateSource:
        p.updateSource === 'auto' ||
        p.updateSource === 'atomgit' ||
        p.updateSource === 'github' ||
        p.updateSource === 'gitee'
          ? p.updateSource
          : prev.updateSource,
      shortcuts:
        p.shortcuts && typeof p.shortcuts === 'object'
          ? (p.shortcuts as Record<string, string>)
          : prev.shortcuts,
      shortcutDefinitions: Array.isArray(p.shortcutDefinitions)
        ? (p.shortcutDefinitions as GeneralPreferences['shortcutDefinitions'])
        : prev.shortcutDefinitions,
    }));
  };

  const applyAiState = useCallback((ai: Record<string, unknown>) => {
    if (typeof ai.defaultProviderId === 'string' && ai.defaultProviderId) {
      setDefaultProviderId(ai.defaultProviderId);
    }
    if (Array.isArray(ai.providers) && ai.providers.length > 0) {
      setProviders(ai.providers as ProviderConfig[]);
    }
  }, []);

  useEffect(() => {
    if (!canAnalyze) {
      setBackToAnalysis(false);
      setView((current) => current === 'analysis' ? 'workspace' : current);
    }
  }, [canAnalyze]);

  useEffect(() => {
    if (!preferences.aiAnalysisEnabled || !desktopConnected) return;
    let active = true;
    void desktopRpc<Record<string, unknown>>('ai.getState')
      .then((ai) => { if (active) applyAiState(ai); })
      .catch(() => {});
    return () => { active = false; };
  }, [preferences.aiAnalysisEnabled, desktopConnected, applyAiState]);

  useEffect(() => {
    if (!isDesktopWebView()) return;

    const navigateFromDesktop = (v: unknown) => {
      if (v === 'workspace' || v === 'analysis' || v === 'settings') {
        setView(v);
      } else if (v === 'labs' || v === 'providers' || v === 'diagnostics' || v === 'about' || v === 'shortcuts') {
        setSettingsTab(v === 'about' ? 'diagnostics' : v === 'providers' ? 'labs' : v);
        setView('settings');
      }
    };

    const applyAgentSession = (active: unknown, reason?: unknown) => {
      if (typeof active !== 'boolean') return;
      const wasActive = activeAgentSession.current;
      activeAgentSession.current = active;
      setAgentSessionActive(active);
      if (!active) {
        agentSubmission.current = null;
        setSubmittingAgent(false);
        const { t } = localizeRef.current;
        if (wasActive && reason === 'disconnected') notify(t("app.aiSessionDisconnected"));
        if (wasActive && reason === 'timeout') notify(t("app.aiSessionTimedOut"));
      }
    };

    const applyDesktopState = (state: Record<string, unknown>) => {
      applyAgentSession(state.agentSessionActive ?? state.agentMode);
      if (state.doctor && typeof state.doctor === 'object') {
        setDoctor(state.doctor as DoctorSnapshot);
      }
      if (state.skills && typeof state.skills === 'object') {
        setSkillsState(state.skills as SkillSyncState);
      }
      if (state.diagnostics && typeof state.diagnostics === 'object') {
        setDiagnosticsInfo(state.diagnostics as DiagnosticsInfo);
      }
      if (state.ai && typeof state.ai === 'object') {
        applyAiState(state.ai as Record<string, unknown>);
      }
      if (state.preferences && typeof state.preferences === 'object') {
        hydratePreferences(state.preferences as Record<string, unknown>);
      }
      if (typeof state.hasDesktopPages === 'boolean') {
        setHasDesktopPages(state.hasDesktopPages);
      }
      if (Array.isArray(state.pages) && typeof state.workspaceGeneration === 'number') {
        const reset = workspaceGeneration.current !== state.workspaceGeneration;
        workspaceGeneration.current = state.workspaceGeneration;
        if (reset) {
          workspaceDirty.current = false;
          history.current = { undo: [], redo: [] };
          pendingFavorites.current.clear();
          setPendingFocusTarget(null);
          setValidation(null);
        }
        const nextPages = (state.pages as GalleryPage[]).map((page) => {
          const pending = pendingFavorites.current.get(page.id);
          const favorite = Boolean(page.favorite);
          if (pending) pending.committed = favorite;
          return { ...page, favorite: pending?.favorite ?? favorite };
        });
        const requestedActive = typeof state.activePageId === 'string' ? state.activePageId : '';
        setPages((current) => {
          if (reset) return nextPages;
          retainPageHistory(nextPages);
          const previous = new Map(current.map((page) => [page.id, page]));
          return nextPages.map((page) => {
            const edited = previous.get(page.id);
            return edited ? { ...page, ...edited, name: page.name, routeHint: page.routeHint, favorite: page.favorite,
              blocksDetected: edited.blocksDetected || page.blocksDetected,
              blocks: edited.blocksDetected || edited.blocks.length ? edited.blocks : page.blocks } : page;
          });
        });
        setActivePageId(requestedActive || nextPages[0]?.id || '');
        if (reset && Array.isArray(state.groupNotes)) {
          setGroupNotes(() => state.groupNotes as GroupNote[]);
        }
      }
      if (state.update && typeof state.update === 'object' && 'status' in state.update) {
        setUpdateStatus(state.update as UpdateCheckResult);
      }
      navigateFromDesktop(state.view);
    };

    const unsub = subscribeDesktopEvents((eventName, data) => {
      if (eventName === 'session.state') {
        applyDesktopState(data);
      } else if (eventName === 'agent.state') {
        applyAgentSession(data.active, data.reason);
      } else if (eventName === 'page.favoriteUpdated') {
        if (data.generation !== workspaceGeneration.current ||
            typeof data.pageId !== 'string' || typeof data.favorite !== 'boolean') return;
        const { pageId, favorite } = data;
        const pending = pendingFavorites.current.get(pageId);
        if (pending) pending.committed = favorite;
        setPages((current) => current.map((page) =>
          page.id === pageId ? { ...page, favorite: pending?.favorite ?? favorite } : page));
      } else if (eventName === 'page.blocksUpdated') {
        const targetId = typeof data.pageId === 'string' ? data.pageId : '';
        const nextBlocks = Array.isArray(data.blocks) ? (data.blocks as ExplodeBlock[]) : [];
        if (targetId && data.generation === workspaceGeneration.current) {
          setPages((current) => current.map((page) =>
            page.id === targetId && !page.blocksDetected
              ? { ...page, blocksDetected: true, blocks: page.blocks.length ? page.blocks : nextBlocks }
              : page));
        }
      } else if (eventName === 'ai.state') {
        applyAiState(data);
      } else if (eventName === 'skills.state') {
        setSkillsState(data as unknown as SkillSyncState);
      } else if (eventName === 'skills.autoSynced') {
        const { t, list } = localizeRef.current;
        const names = Array.isArray(data.updatedHosts)
          ? list.format(data.updatedHosts as string[])
          : '';
        const ver = typeof data.skillVersion === 'string' ? data.skillVersion : '';
        if (names) {
          notify(t("app.skillsAutoSynced", { hosts: names, versionSuffix: ver ? t("app.skillVersionSuffix", { version: ver }) : '' }));
        }
      } else if (eventName === 'workspace.trackChanges') {
        if (data.generation === workspaceGeneration.current) workspaceDirty.current = false;
      } else if (eventName === 'workspace.requestSnapshot') {
        if (typeof data.request !== 'string') return;
        // The host waits for a reply even if the edited image cannot be encoded.
        // An empty reply cancels the save. Never retry an already dispatched snapshot.
        const request = data.request;
        void prepareWorkspaceSnapshot()
          .catch((error) => {
            notify(error instanceof Error ? error.message : localizeRef.current.t("workspace.couldNotSaveTheProject"));
            return undefined;
          })
          .then((payload) => desktopRpc('workspace.snapshot', { request, payload }))
          .catch((error) => notify(error instanceof Error ? error.message : localizeRef.current.t("workspace.couldNotSaveTheProject")));
      } else if (eventName === 'updates.result') {
        setUpdateStatus(data as unknown as UpdateCheckResult);
        if (typeof data.message === 'string') notify(data.message);
      } else if (eventName === 'updates.progress') {
        setUpdateProgress(data as unknown as UpdateProgress);
        if (typeof data.message === 'string') notify(data.message);
      } else if (eventName === 'view.navigate') {
        navigateFromDesktop(data.view);
      }
    });

    let active = true;
    desktopHandshake.current ??= desktopRpc<Record<string, unknown>>('bridge.handshake');
    desktopHandshake.current.then((res) => {
        if (!active) return;
        applyDesktopState(res);
        setDesktopConnected(true);
      })
      .catch((err) => {
        console.warn('[EditHere Bridge] handshake failed:', err);
      });

    return () => {
      active = false;
      unsub();
    };
  }, [applyAiState]);

  const previewImportSequence = useRef(0);
  const handleImportImage = (file: File, title?: string) => {
    const objectUrl = URL.createObjectURL(file);
    const img = new Image();
    img.onload = () => {
      const id = `import-${++previewImportSequence.current}`;
      const baseName = title ?? (file.name.replace(/\.[^.]+$/, '') || file.name);
      const names = new Set(workspace.current.pages.map((page) => page.name.toLowerCase()));
      let cleanName = baseName;
      for (let number = 2; names.has(cleanName.toLowerCase()); number++) {
        cleanName = `${baseName} ${number}`;
      }
      const naturalW = img.naturalWidth || 800;
      const naturalH = img.naturalHeight || 480;
      const blocks = detectImageRegions(img, naturalW, naturalH);
      const newPage: GalleryPage = {
        id,
        name: cleanName,
        routeHint: file.name,
        width: naturalW,
        height: naturalH,
        imageUrl: objectUrl,
        blocks,
        annotations: [],
      };
      setPages((prev) => [...prev, newPage]);
      setActivePageId(id);
      setView('workspace');
      notify(t("app.imageImported", { name: cleanName, width: naturalW, height: naturalH, count: blocks.length }));
    };
    img.onerror = () => {
      URL.revokeObjectURL(objectUrl);
      notify(t("app.couldNotOpenTheFile"));
    };
    img.src = objectUrl;
  };

  const handleChangeTheme = (nextTheme: ThemeMode) => {
    if (isDesktopWebView()) {
      void handleSaveSettingsPatch({ theme: nextTheme });
    } else {
      setTheme(nextTheme);
    }
  };

  const notifyLanguageChange = (updated: Record<string, unknown>) => {
    const language = updated.language;
    if (language !== 'system' && language !== 'zh_CN' && language !== 'zh_TW' && language !== 'en') return;
    const effective = updated.effectiveLanguage;
    const effectiveLanguage = effective === 'zh_CN' || effective === 'zh_TW' || effective === 'en' ? effective : undefined;
    const nextLocale = resolveLocale(language, effectiveLanguage, browserLocale);
    const nextT = createTranslator(nextLocale);
    notify(nextT("settings.displayLanguageChangedTo", { language: nextT(LANGUAGE_LABEL_KEYS[language]) }));
  };

  const handleSaveSettingsPatch = async (patch: Record<string, unknown>): Promise<{ ok: boolean; error?: string }> => {
    if (!isDesktopWebView()) {
      setPreferences((prev) => ({
        ...prev,
        ...(patch as Partial<GeneralPreferences>),
      }));
      if ('language' in patch) notifyLanguageChange(patch);
      return { ok: true };
    }
    try {
      const updated = await desktopRpc<Record<string, unknown>>('settings.save', patch);
      hydratePreferences(updated);
      if ('language' in patch) notifyLanguageChange(updated);
      return { ok: true };
    } catch (err) {
      const msg = err instanceof Error ? err.message : t("app.couldNotSaveSettings");
      notify(msg);
      return { ok: false, error: msg };
    }
  };

  const handleResetShortcuts = async () => {
    if (!isDesktopWebView()) {
      setPreferences((prev) => ({
        ...prev,
        shortcuts: previewDefaults.shortcuts,
      }));
      notify(t("app.defaultShortcutsRestored"));
      return;
    }
    try {
      const updated = await desktopRpc<Record<string, unknown>>('settings.resetShortcuts');
      hydratePreferences(updated);
      notify(t("app.defaultShortcutsRestored"));
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotRestoreDefaultShortcuts"));
    }
  };

  const handleResetDefaults = async () => {
    if (!isDesktopWebView()) {
      setTheme('system');
      setPreferences(previewDefaults);
      const defaultLocale = resolveLocale('system', undefined, browserLocale);
      notify(createTranslator(defaultLocale)("app.allDefaultsRestored"));
      return;
    }
    try {
      const updated = await desktopRpc<Record<string, unknown>>('settings.resetDefaults');
      hydratePreferences(updated);
      const effective = updated.effectiveLanguage;
      const defaultLocale = effective === 'zh_CN' || effective === 'zh_TW' || effective === 'en' ? effective : locale;
      notify(createTranslator(defaultLocale)("app.allDefaultsRestored"));
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotRestoreDefaults"));
    }
  };

  const handleSaveProviders = async (nextDefaultId: string, nextProviders?: ProviderConfig[]) => {
    if (!isDesktop) {
      if (nextProviders) setProviders(nextProviders);
      setDefaultProviderId(nextDefaultId);
      return true;
    }
    try {
      const saved = await desktopRpc<Record<string, unknown>>('ai.saveProviders', {
        defaultProviderId: nextDefaultId,
        providers: nextProviders?.map((p) => ({
          id: p.id,
          name: p.name,
          model: p.model,
          endpoint: p.endpoint,
          protocol: p.protocol,
          timeout: Number(p.timeout) || 120,
          note: p.note,
          key: p.key,
          keyEdited: Boolean(p.keyEdited),
        })),
      });
      // The host returns sanitized profiles. A failed write must never promote a draft or its API key.
      applyAiState(saved);
      return true;
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotSaveProviderSettings"));
      return false;
    }
  };

  const handleTestProvider = async (cfg: ProviderConfig): Promise<{ ok: boolean; message: string }> => {
    if (!isDesktopWebView()) {
      await new Promise((r) => setTimeout(r, 550));
      return { ok: true, message: t("app.previewConnectionTestPassedWithoutUsingAny") };
    }
    try {
      const res = await desktopRpc<{ ok?: boolean; reply?: string }>(
        'ai.testConnection',
        {
          id: cfg.id,
          endpoint: cfg.endpoint,
          model: cfg.model,
          protocol: cfg.protocol,
          timeout: Number(cfg.timeout) || 120,
          key: cfg.key,
        },
        45000
      );
      return {
        ok: true,
        message: res?.reply ? t("app.connectedSuccessfullyReply", { reply: res.reply }) : t("app.connectionTestPassed"),
      };
    } catch (err) {
      return {
        ok: false,
        message: err instanceof Error ? err.message : t("app.connectionTestFailed"),
      };
    }
  };

  const handleCaptureStart = async (append = false) => {
    if (!isDesktopWebView()) {
      notify(t("app.theDesktopAppHidesThisWindowAnd"));
      return;
    }
    try {
      await desktopRpc('capture.start', { append });
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotStartCapture"));
    }
  };

  const selectPage = (pageId: string) => {
    setActivePageId(pageId);
    if (isDesktopWebView()) {
      void desktopRpc('page.select', { pageId }).catch(() => {});
    }
  };

  const [validation, setValidation] = useState<{
    snapshot: typeof workspaceState;
    generation: number;
    issues: ValidationIssue[];
  } | null>(null);
  const [pendingFocusTarget, setPendingFocusTarget] = useState<ValidationTarget | null>(null);
  const [validationCursor, setValidationCursor] = useState(0);
  const [savingDraft, setSavingDraft] = useState(false);
  const validationIssues = useMemo(() => {
    if (!validation || validation.generation !== workspaceGeneration.current) return [];
    if (validationSnapshotMatches(validation.snapshot, workspaceState)) return validation.issues;
    const liveIssues = collectPreviewIssues(pages, groupNotes);
    return validation.issues.flatMap((issue) => {
      const original = resolveValidationTarget(issue, validation.snapshot.pages, validation.snapshot.groupNotes);
      if (!original) return [];
      // Re-resolve only stable identities after edits. Ambiguous indices belong to the submitted snapshot.
      const originalPage = validation.snapshot.pages.find(({ id }) => id === original.pageId);
      const currentPage = pages.find(({ id }) => id === original.pageId);
      const before = originalPage ? originalPage.annotations[original.index] : validation.snapshot.groupNotes[original.index];
      const current = currentPage?.annotations ?? (original.pageId ? [] : groupNotes);
      let index = current.findIndex((item) => item === before);
      if (index < 0 && before?.id && current.filter(({ id }) => id === before.id).length === 1 &&
          (originalPage?.annotations ?? validation.snapshot.groupNotes).filter(({ id }) => id === before.id).length === 1) {
        index = current.findIndex(({ id }) => id === before.id);
      }
      if (index < 0) return [];
      const live = liveIssues.find((live) =>
        live.reason === issue.reason && live.pageId === original.pageId &&
        (live.noteIndex ?? live.groupNoteIndex) === index + 1);
      if (live) return [{ ...issue, ...live }];
      if (issue.reason === 'invalid_geometry' && currentPage && originalPage &&
          current[index] === before && currentPage.width === originalPage.width && currentPage.height === originalPage.height) {
        return [{ ...issue, pageIndex: pages.indexOf(currentPage) + 1, noteIndex: index + 1 }];
      }
      return [];
    });
  }, [validation, workspaceState]);

  const focusValidationIssue = (issue: ValidationIssue) => {
    const latest = workspace.current;
    const target = resolveValidationTarget(issue, latest.pages, latest.groupNotes);
    if (!target) return;
    setBackToAnalysis(false);
    setView('workspace');
    if (target.pageId) selectPage(target.pageId);
    setPendingFocusTarget(target);
  };

  const showValidation = (issues: ValidationIssue[]) => {
    if (!issues.length) return false;
    setValidation({ snapshot: workspace.current, generation: workspaceGeneration.current, issues });
    const index = issues.findIndex((issue) =>
      resolveValidationTarget(issue, workspace.current.pages, workspace.current.groupNotes));
    setValidationCursor(Math.max(0, index));
    setView('workspace');
    if (index >= 0) focusValidationIssue(issues[index]);
    return true;
  };

  const nextValidationIssue = () => {
    for (let step = 1; step <= validationIssues.length; ++step) {
      const index = (validationCursor + step) % validationIssues.length;
      const issue = validationIssues[index];
      if (!resolveValidationTarget(issue, pages, groupNotes)) continue;
      setValidationCursor(index);
      focusValidationIssue(issue);
      return;
    }
  };

  const captureValidationContext = (): ValidationErrorHandler => {
    const snapshot = workspace.current;
    const generation = workspaceGeneration.current;
    return (error) => {
      const issues = parseValidationIssuesFromError(error);
      if (!issues.length) return false;
      if (generation === workspaceGeneration.current && validationSnapshotMatches(snapshot, workspace.current))
        return showValidation(issues);
      return true;
    };
  };

  const checkPreviewValidation = (confirmParents = true) =>
    !isDesktop && showValidation(collectPreviewIssues(workspace.current.pages, workspace.current.groupNotes, confirmParents));

  const saveValidationDraft = async () => {
    if (savingDraft) return;
    const snapshot = buildDraftExportSnapshot(pages, groupNotes, validationIssues);
    const text = JSON.stringify(snapshot, null, 2);
    const defaultName = `edithere-draft-${snapshot.exportedAt.replace(/[:.]/g, '-')}.json`;
    setSavingDraft(true);
    try {
      if (isDesktop) {
        const result = await desktopRpc<{ saved: boolean }>('file.saveText', { text, defaultName }, 0);
        if (!result.saved) return;
      } else {
        const url = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
        const link = document.createElement('a');
        link.href = url;
        link.download = defaultName;
        link.click();
        URL.revokeObjectURL(url);
      }
      notify(t('validation.draftSaved'));
    } catch (error) {
      notify(error instanceof Error ? error.message : t('workspace.exportFailed'));
    } finally {
      setSavingDraft(false);
    }
  };

  const removePage = async (pageId: string): Promise<boolean> => {
    if (isDesktopWebView()) {
      try {
        await desktopRpc('page.remove', { pageId });
        return true;
      } catch {
        notify(t("workspace.couldNotRemovePage"));
        return false;
      }
    }

    const current = workspace.current.pages;
    const index = current.findIndex((page) => page.id === pageId);
    if (index === -1) return true;
    const next = current.filter((page) => page.id !== pageId);
    retainPageHistory(next);
    updateWorkspace((state) => ({ pages: next, groupNotes: next.length ? state.groupNotes : [] }));
    setActivePageId((active) => active === pageId ? (next[index] ?? next[index - 1])?.id ?? '' : active);
    const removedUrl = current[index].imageUrl;
    if (removedUrl?.startsWith('blob:')) URL.revokeObjectURL(removedUrl);
    return true;
  };

  const favoritePage = async (pageId: string, favorite: boolean) => {
    const page = workspace.current.pages.find((item) => item.id === pageId);
    if (!page || pendingFavorites.current.has(pageId)) return;
    const setFavorite = (value: boolean) => setPages((current) => current.map((item) =>
      item.id === pageId ? { ...item, favorite: value } : item));
    setFavorite(favorite);
    if (!isDesktopWebView()) return;

    const pending = { favorite, committed: Boolean(page.favorite) };
    pendingFavorites.current.set(pageId, pending);
    try {
      const result = await desktopRpc<{ favorite: boolean }>('page.favorite', { pageId, favorite });
      if (pendingFavorites.current.get(pageId) === pending) setFavorite(result.favorite);
    } catch (err) {
      if (pendingFavorites.current.get(pageId) === pending) {
        setFavorite(pending.committed);
        notify(err instanceof Error ? err.message : t("workspace.couldNotUpdateThePage"));
      }
    } finally {
      if (pendingFavorites.current.get(pageId) === pending) pendingFavorites.current.delete(pageId);
    }
  };

  const changePage = async (pageId: string, change: { name: string } | { offset: -1 | 1 }) => {
    if (isDesktopWebView()) {
      try {
        await desktopRpc('name' in change ? 'page.rename' : 'page.move', { pageId, ...change });
      } catch (err) {
        notify(err instanceof Error ? err.message : t("workspace.couldNotUpdateThePage"));
      }
      return;
    }
    updateWorkspace((state) => {
      const index = state.pages.findIndex((page) => page.id === pageId);
      if (index < 0) return state;
      const pages = [...state.pages];
      if ('name' in change) {
        pages[index] = { ...pages[index], name: change.name };
      } else if (pages[index + change.offset]) {
        const [page] = pages.splice(index, 1);
        pages.splice(index + change.offset, 0, page);
      }
      return { ...state, pages };
    });
  };

  const reorderPage = async (pageId: string, targetIndex: number) => {
    if (isDesktopWebView()) {
      try {
        await desktopRpc('page.reorder', { pageId, targetIndex });
      } catch (err) {
        notify(err instanceof Error ? err.message : t("workspace.couldNotUpdateThePage"));
      }
      return;
    }
    updateWorkspace((state) => {
      const index = state.pages.findIndex((page) => page.id === pageId);
      if (index < 0) return state;
      const clamped = Math.max(0, Math.min(targetIndex, state.pages.length - 1));
      if (clamped === index) return state;
      const pages = [...state.pages];
      const [page] = pages.splice(index, 1);
      pages.splice(clamped, 0, page);
      return { ...state, pages };
    });
  };

  const handleRequestOpenFiles = async (): Promise<boolean> => {
    if (!isDesktopWebView()) return false;
    try {
      const result = await desktopRpc<{ cancelled?: boolean }>('file.openDialog', {}, 0);
      if (!result.cancelled) setView('workspace');
      return true;
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotOpenTheFile"));
      return true;
    }
  };

  const previewFileInput = useRef<HTMLInputElement>(null);
  const openFiles = async () => {
    if (!await handleRequestOpenFiles()) previewFileInput.current?.click();
  };

  const isImageDecodeRejection = (error: unknown) => error instanceof DesktopRpcError &&
    (error.code === 'image_unsupported_format' || error.code === 'image_unreadable');

  const importDesktopImage = async (file: File) => {
    const sendImage = async (image: Blob, name: string) => {
      const dataUrl = await new Promise<string>((resolve, reject) => {
        const reader = new FileReader();
        reader.onload = () => resolve(String(reader.result));
        reader.onerror = () => reject(reader.error);
        reader.readAsDataURL(image);
      });
      await desktopRpc('image.import', { name, base64: dataUrl.split(',')[1] });
    };

    const maxBytes = 48 * 1024 * 1024;
    const fileLimit = () => new DesktopRpcError(t("app.imageFileTooLarge"), 'image_file_too_large');
    if (file.size > maxBytes) throw fileLimit();

    try {
      await sendImage(file, file.name);
      return;
    } catch (originalError) {
      if (!isImageDecodeRejection(originalError)) throw originalError;

      let png: Blob;
      let url: string | undefined;
      let image: HTMLImageElement | undefined;
      let canvas: HTMLCanvasElement | undefined;
      try {
        url = URL.createObjectURL(file);
        image = new Image();
        image.src = url;
        await image.decode();
        const { naturalWidth: width, naturalHeight: height } = image;
        if (width <= 0 || height <= 0) throw originalError;
        if (width > 32767 || height > 32767 || width * height > 32000000)
          throw new DesktopRpcError(t("app.imageDimensionsExceeded"), 'image_dimensions_exceeded');

        canvas = document.createElement('canvas');
        canvas.width = width;
        canvas.height = height;
        const context = canvas.getContext('2d');
        if (!context) throw originalError;
        context.drawImage(image, 0, 0);
        const target = canvas;
        const blob = await new Promise<Blob | null>((resolve) => target.toBlob(resolve, 'image/png'));
        if (!blob || !blob.size || blob.type !== 'image/png') throw originalError;
        if (blob.size > maxBytes) throw fileLimit();
        png = blob;
      } catch (error) {
        if (error instanceof DesktopRpcError) throw error;
        throw originalError;
      } finally {
        if (image) image.removeAttribute('src');
        if (url !== undefined) URL.revokeObjectURL(url);
        if (canvas) canvas.width = canvas.height = 0;
      }

      await sendImage(png, (file.name.replace(/\.[^.]*$/, '') || 'Screenshot') + '.png');
    }
  };

  const pasteDesktopImage = (embed = false) => desktopRpc<{
    pasted: boolean; images?: { name: string; dataUrl: string }[];
  }>('clipboard.pasteImage', embed ? { embed: true } : undefined);

  // Resolves clipboard file paths natively and opens the first video it finds.
  // Returns true when a video path was found and submitted; false otherwise.
  const openVideoFromClipboard = async (): Promise<boolean> => {
    try {
      const res = await desktopRpc<{ paths?: string[] }>('clipboard.readFilePaths');
      const videoPath = (res.paths ?? []).find(isVideoPath);
      if (!videoPath) return false;
      const opened = await desktopRpc<{ opened?: boolean }>('video.openPath', { path: videoPath });
      if (!opened.opened) {
        notify(t("app.couldNotOpenTheFile"));
        return false;
      }
      return true;
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotOpenTheFile"));
      return false;
    }
  };

  const importDesktopImages = async (files: File[], reportError?: (message: string) => void) => {
    const batch = { succeeded: 0, firstError: undefined as string | undefined, canPasteNative: files.length > 0 };
    for (const file of files) {
      try {
        await importDesktopImage(file);
        batch.succeeded++;
        setView('workspace');
      } catch (error) {
        const message = error instanceof Error ? error.message : t("app.couldNotOpenTheFile");
        batch.firstError ??= message;
        batch.canPasteNative &&= isImageDecodeRejection(error);
        reportError?.(message);
      }
    }
    batch.canPasteNative &&= batch.succeeded === 0;
    return batch;
  };

  const importImageFiles = async (files: File[], paste = false) => {
    if (!isDesktopWebView()) {
      for (const file of files) handleImportImage(file);
      return;
    }
    const batch = await importDesktopImages(files, paste ? undefined : notify);
    if (!paste || batch.firstError === undefined) return;

    if (batch.canPasteNative) {
      try {
        if ((await pasteDesktopImage()).pasted) return;
      } catch (error) {
        notify(error instanceof Error ? error.message : t("app.couldNotPasteTheClipboardImage"));
        return;
      }
    }
    notify(batch.firstError);
  };

  const importImageFilesRef = useRef(importImageFiles);
  importImageFilesRef.current = importImageFiles;

  const embeddedDropRef = useRef<EmbeddedDropTarget | null>(null);
  const pasteImage = async (intoCanvas = false) => {
    const target = intoCanvas ? embeddedDropRef.current : null;
    try {
      if (isDesktopWebView()) {
        if (await openVideoFromClipboard()) return;
        const result = await pasteDesktopImage(!!target);
        if (target && result.images) {
          const files = await Promise.all(result.images.map(async ({ name, dataUrl }) =>
            new File([await (await fetch(dataUrl)).blob()], name, { type: 'image/png' })));
          if (files.length && embeddedDropRef.current?.canvas === target.canvas) target.embed(files);
        }
        if (result.pasted) return;
      } else {
        const items = await navigator.clipboard.read();
        for (const item of items) {
          const type = item.types.find((format) => format.startsWith('image/'));
          if (type) {
            const image = await item.getType(type);
            const file = new File([image], `clipboard.${type.split('/')[1]}`, { type });
            if (target) target.embed([file]);
            else handleImportImage(file, 'Clipboard');
            return;
          }
        }
      }
      notify(t("app.theClipboardHasNoImage"));
    } catch (err) {
      notify(err instanceof Error ? err.message : t("app.couldNotPasteTheClipboardImage"));
    }
  };

  const pasteImageRef = useRef(pasteImage);
  pasteImageRef.current = pasteImage;
  const dropLabels = useRef({ embed: '', page: '' });
  dropLabels.current = { embed: t('workspace.dropEmbedImage'), page: t('workspace.dropAddPage') };
  useEffect(() => {
    const handleFullscreen = (event: KeyboardEvent) => {
      if (!isDesktopWebView() || event.key !== 'F11' || event.repeat) return;
      event.preventDefault();
      void desktopRpc('window.fullscreen').catch(() => {});
    };
    window.addEventListener('keydown', handleFullscreen, true);
    const clearDropWatch = embeddedImages.watchDrop({
      zone: () => embeddedDropRef.current,
      labels: () => dropLabels.current,
      onEmbed: (files, event, target) => target.embed(files, event),
      onOpen: (files) => {
        const video = files.find(isVideoFile);
        const project = files.length === 1 && /\.(?:edithere|json)$/i.test(files[0].name) &&
          !/\.edithere-web\.json$/i.test(files[0].name);
        if ((video || project) && isDesktopWebView() &&
            postMessageWithAdditionalObjects({ type: 'drop-files' }, files)) return;
        void importImageFilesRef.current(video ? files.filter((file) => !isVideoFile(file)) : files);
      },
    });
    const handlePaste = (event: ClipboardEvent) => {
      if (event.defaultPrevented ||
          (event.target instanceof Element && event.target.closest(TEXT_INPUT_SELECTOR))) return;
      const clipboardFiles = Array.from(event.clipboardData?.files ?? []);
      const hasVideo = clipboardFiles.some(isVideoFile);
      const imageFiles = clipboardFiles.filter((file) => file.type.startsWith('image/'));
      const target = embeddedDropRef.current;
      const canvasPaste = !!target && event.target instanceof Node && target.canvas.contains(event.target);
      if (!hasVideo && imageFiles.length) {
        event.preventDefault();
        if (canvasPaste) target.embed(imageFiles);
        else void importImageFilesRef.current(imageFiles, true);
        return;
      }
      if (isDesktopWebView()) {
        // A video in the clipboard, or a file-manager copy whose files are not
        // exposed to clipboardData.files, is resolved natively by path.
        event.preventDefault();
        void pasteImageRef.current(canvasPaste);
      }
    };
    window.addEventListener('paste', handlePaste);
    return () => {
      window.removeEventListener('keydown', handleFullscreen, true);
      clearDropWatch();
      window.removeEventListener('paste', handlePaste);
    };
  }, []);

  const closeWorkspace = () => {
    if (isDesktopWebView()) void desktopRpc('window.close').catch(() => {});
  };

  const appShortcutActions = useRef({ open: openFiles, paste: pasteImage, close: closeWorkspace });
  appShortcutActions.current = { open: openFiles, paste: pasteImage, close: closeWorkspace };

  const handleViewShortcut = (event: KeyboardEvent) => {
    if (event.defaultPrevented || !(event.ctrlKey || event.metaKey) || event.altKey || event.shiftKey) return;
    const nextView = event.key === '1' ? 'workspace' : event.key === '2' && canAnalyze ? 'analysis'
      : event.key === '3' || event.key === ',' ? 'settings' : undefined;
    if (!nextView) return;
    event.preventDefault();
    setView(nextView);
  };

  const workspaceIsOpen = view === 'workspace' && pages.length > 0;
  const workspaceIsEmpty = view === 'workspace' && pages.length === 0;
  useEffect(() => {
    if (workspaceIsOpen) return;
    const matchShortcut = createShortcutMatcher(
      preferences.shortcuts,
      workspaceIsEmpty ? ['open', 'paste', 'close'] as const : ['open', 'paste'] as const,
    );
    const onKeyDown = (event: KeyboardEvent) => {
      if (!canHandleShortcut(event) || event.repeat) return;
      const action = matchShortcut(event);
      if (action) {
        if (action === 'paste') event.preventDefault();
        void appShortcutActions.current[action]();
        return;
      }
      handleViewShortcut(event);
    };
    window.addEventListener('keydown', onKeyDown, true);
    return () => window.removeEventListener('keydown', onKeyDown, true);
  }, [preferences.shortcuts, canAnalyze, workspaceIsEmpty, workspaceIsOpen]);

  const handleCompleteAgent = async () => {
    if (!agentSessionActive || submittingAgent || agentSubmission.current) return;
    if (checkPreviewValidation()) return;
    const handleValidation = captureValidationContext();
    const submission = Symbol();
    agentSubmission.current = submission;
    setSubmittingAgent(true);
    try {
      if (isDesktop) {
        const redactedPayload = await attachRedactedPagesToPayload(pages, groupNotes, t);
        if (agentSubmission.current !== submission) return;
        const res = await desktopRpc<{ annotations?: number }>(
          'agent.complete',
          { payload: redactedPayload },
          0
        );
        notify(t("app.returnedAnnotationsToTheAi", { count: res.annotations ?? totalNotesCount }));
        return;
      }
      const payload = buildFeedbackPayload(pages, groupNotes);
      const receipt = await previewShellBridge(t).submitAgentSession(payload);
      notify(t("app.annotatedPagesGroupNotes", {
        message: receipt.message,
        pages: 'pages' in payload ? payload.pages.length : Number(payload.objects.length > 0),
        notes: 'groupNotes' in payload ? payload.groupNotes.length : 0,
      }));
    } catch (err) {
      if (agentSubmission.current === submission && !handleValidation(err))
        notify(err instanceof Error ? err.message : t("app.couldNotReturnTheAnnotations"));
    } finally {
      if (agentSubmission.current === submission) {
        agentSubmission.current = null;
        setSubmittingAgent(false);
      }
    }
  };

  const handleCancelAgent = async () => {
    if (isDesktopWebView()) {
      await desktopRpc('agent.cancel').catch(() => {});
      notify(t("app.aiSessionCanceled"));
      return;
    }
    const receipt = await previewShellBridge(t).cancelAgentSession();
    notify(receipt.message);
  };

  const handleRefreshSkills = async () => {
    if (!isDesktopWebView()) {
      onToastSkillSync(t("app.skillStatusRefreshedInPreview"));
      return;
    }
    try {
      const res = await desktopRpc<SkillSyncState>('skills.getStatus');
      if (res && Array.isArray(res.hosts)) {
        setSkillsState(res);
      }
    } catch (err) {
      console.warn('Failed to read Skill status', err);
      notify(t("app.couldNotLoadSkillStatusTryAgain"));
    }
  };

  const onToastSkillSync = (msg: string) => notify(msg);

  const handleSyncSkills = async (
    opts: { hostIds?: string[]; onlyUpdateInstalled?: boolean; force?: boolean } = {}
  ) => {
    if (!isDesktopWebView()) {
      setSkillsState((prev) => ({
        ...prev,
        outdatedCount: 0,
        hosts: prev.hosts.map((h) => {
          if (opts.hostIds?.length && !opts.hostIds.includes(h.id)) return h;
          if ((opts.onlyUpdateInstalled ?? true) && h.status === 'not-installed') return h;
          return {
            ...h,
            installed: true,
            installedVersion: prev.bundledSkillVersion,
            status: 'up-to-date',
          };
        }),
      }));
      notify(t("app.previewSkillSyncedToV", { version: skillsState.bundledSkillVersion }));
      return;
    }
    setSyncingSkills(true);
    try {
      const res = await desktopRpc<{
        results?: SkillSyncActionResult[];
        skills?: SkillSyncState;
      }>('skills.sync', {
        hostIds: opts.hostIds ?? [],
        onlyUpdateInstalled: opts.onlyUpdateInstalled ?? true,
        force: opts.force ?? false,
      });
      if (res?.skills) {
        setSkillsState(res.skills);
      }
      const list = Array.isArray(res?.results) ? res.results : [];
      const changed = list.filter((r) => r.state === 'updated' || r.state === 'installed');
      const failed = list.filter((r) => r.state === 'failed');
      if (failed.length > 0) {
        notify(failed[0].error || t("app.skillSyncFailedFor", { host: failed[0].name }), 7000);
      } else if (changed.length > 0) {
        const names = localizeRef.current.list.format(changed.map((r) => r.name));
        const ver = res?.skills?.bundledSkillVersion ?? skillsState.bundledSkillVersion;
        notify(t("app.syncedTheSkillForToV", { hosts: names, version: ver }));
      } else if (list.some((r) => r.state === 'skipped-newer')) {
        notify(t("app.skippedAiAssistantsWithANewerSkill"));
      } else {
        notify(t("app.assistantSkillsAreUpToDateAnd"));
      }
    } catch (err) {
      console.warn('Failed to get Skill sync results', err);
      notify(t("app.couldNotLoadSkillSyncResultsRefresh"), 7000);
    } finally {
      setSyncingSkills(false);
    }
  };

  const actionableSkillHosts = skillsState.hosts.filter(
    (h) => h.status === 'outdated' || h.status === 'legacy' || h.status === 'path-stale'
  );

  const presets = providerPresets(t);
  const visibleProviders = isDesktopWebView() ? providers.map((provider) => {
    const preset = presets.find((item) => item.id === provider.id);
    return preset ? { ...provider, name: preset.name } : provider;
  }) : providers;
  const analysisProviders = visibleProviders.filter((provider) => provider.saved);
  const analysisProvider = analysisProviders.find((provider) => provider.id === defaultProviderId) ?? analysisProviders[0];
  const totalNotesCount = pages.reduce((acc, p) => acc + p.annotations.length, 0) + groupNotes.length;

  const viewTitle = t(VIEW_TITLES[view]);
  return (
    <I18nProvider locale={locale} viewTitle={viewTitle}>
      <div className="app-shell">
        {!isDesktopWebView() && (
          <input
            ref={previewFileInput}
            type="file"
            accept="image/*"
            multiple
            hidden
            onChange={(event) => {
              for (const file of Array.from(event.currentTarget.files ?? [])) handleImportImage(file);
              event.currentTarget.value = '';
            }}
          />
        )}
        {/* Full-Width Seamless Translucent Window Header (Zero Left Sidebar) */}
        <header className="topbar">
          <div className="topbar-left">
            <button
              className="brand-lockup-btn"
              aria-label={t("app.edithereWorkspace")}
              title={t("app.returnToWorkspace")}
              onClick={() => {
                setBackToAnalysis(false);
                setView('workspace');
              }}
            >
              <img className="brand-squircle" src="./brand/edithere.svg" alt={t("app.edithereIcon")} />
              <img
                className="brand-wordmark"
                src={isDark ? './brand/edithere-wordmark-light.svg' : './brand/edithere-wordmark.svg'}
                alt="EditHere"
              />
            </button>
            <span className="topbar-divider" />
            <span className="topbar-view-title">{viewTitle}</span>
            <span className="topbar-meta">
              <span>{t("app.pageCount", { count: pages.length })}</span>
              <span>·</span>
              <span>{t("app.noteCount", { count: totalNotesCount })}</span>
            </span>
          </div>

          <div className="topbar-right">
            <button className="button secondary sm" onClick={() => void handleCaptureStart()} title={t("app.captureTheScreen")}>
              <CaptureIcon size={14} />{t("app.screenshot")}</button>

            {!isDesktop && (
              <div className="segmented-control" aria-label={t("app.workMode")}>
                <button className={agentSessionActive ? 'selected' : ''} onClick={() => setAgentSessionActive(true)}>{t("app.agentSession")}</button>
                <button className={!agentSessionActive ? 'selected' : ''} onClick={() => setAgentSessionActive(false)}>{t("app.standalone")}</button>
              </div>
            )}

            {agentSessionActive && (
              <>
                <span className="session-pill">
                  <span className="session-dot" />{t("app.aiIsWaitingForYourAnnotations")}</span>
                <button className="button secondary sm" onClick={handleCancelAgent} disabled={submittingAgent}>{t("app.cancel")}</button>
              </>
            )}
            <button
              className="button primary sm"
              onClick={handleCompleteAgent}
              disabled={!agentSessionActive || submittingAgent}
              title={t(submittingAgent ? "app.submittingAnnotationsToAi" :
                agentSessionActive ? "app.finishAndReturnToAiTooltip" : "app.noWaitingAiSessionTooltip")}
            >
              <SendIcon size={14} />{t("app.finishAndReturnToAi")}
            </button>

            <span className="topbar-divider" />

            <button
              className="icon-button"
              aria-label={isDark ? t("app.switchToLight") : t("app.switchToDark")}
              title={isDark ? t("app.switchToLightAppearance") : t("app.switchToDarkAppearance")}
              onClick={() => handleChangeTheme(isDark ? 'light' : 'dark')}
            >
              {isDark ? <SunIcon size={16} /> : <MoonIcon size={16} />}
            </button>

            <button
              className={`icon-button ${view === 'settings' ? 'is-active' : ''}`}
              aria-label={t("app.settingsAndAbout")}
              title={t("app.settingsAndAboutCtrl")}
              onClick={() => {
                if (view !== 'settings') setBackToAnalysis(view === 'analysis');
                setView(view === 'settings' ? (backToAnalysis ? 'analysis' : 'workspace') : 'settings');
              }}
            >
              <SettingsIcon size={16} />
            </button>
          </div>
        </header>

        {/* Main Content Area */}
        <main className={`app-main ${view === 'workspace' ? 'is-workspace' : 'is-page-view'}`}>
          {!agentSessionActive && !skillBannerDismissed && skillsState.sourceAvailable && actionableSkillHosts.length > 0 && (
            <div className="skill-update-banner" role="region" aria-label={t("app.skillSyncReminder")}>
              <div className="skill-update-banner-main">
                <ShieldOkIcon size={15} style={{ color: 'var(--warning)' }} />
                <span>{t("app.skillReminderDetail", {
                  count: actionableSkillHosts.length,
                  version: skillsState.bundledSkillVersion,
                  hosts: localize.list.format(actionableSkillHosts.map((host) => host.name)),
                })}
                </span>
              </div>
              <div className="skill-update-banner-actions">
                <button
                  className="button primary sm"
                  disabled={syncingSkills}
                  onClick={() => void handleSyncSkills({ onlyUpdateInstalled: true })}
                >
                  {syncingSkills ? t("app.syncing") : t("app.syncAll")}
                </button>
                <button
                  className="button secondary sm"
                  onClick={() => {
                    setSettingsTab('diagnostics');
                    setView('settings');
                  }}
                >{t("app.manage")}</button>
                <button
                  className="icon-button"
                  aria-label={t("app.dismissSkillReminder")}
                  onClick={() => setSkillBannerDismissed(true)}
                >
                  <CloseIcon size={14} />
                </button>
              </div>
            </div>
          )}
          {view === 'workspace' && pages.length === 0 && (
            <section className="canvas-surface workspace-empty" aria-label={t("app.emptyWorkspace")}>
              <div>
                <button className="button primary" onClick={() => void handleCaptureStart()}>
                  <CaptureIcon size={16} />{t("app.screenshotTooltip")}</button>
                <button className="button secondary" onClick={() => void openFiles()}>
                  <OpenFolderIcon size={16} />{t("app.openImageOrProject")}</button>
              </div>
            </section>
          )}
          {view === 'workspace' && validationIssues.length > 0 && (() => {
            const issue = validationIssues[Math.min(validationCursor, validationIssues.length - 1)];
            const target = resolveValidationTarget(issue, pages, groupNotes);
            const location = issue.scope === 'page_note'
              ? t('validation.pageNote', { page: issue.pageIndex ?? 1, note: issue.noteNumber ?? issue.noteIndex ?? 1 })
              : issue.scope === 'group_note'
                ? t('validation.groupNote', { note: (target && groupNotes[target.index]?.number) || issue.groupNoteIndex || 1 })
                : '';
            return (
              <div className="validation-banner validation-error" role="alert">
                <span>{location} {validationMessage(t, issue)}</span>
                <button className="button secondary sm" onClick={nextValidationIssue}>{t('validation.next')}</button>
                <button className="button secondary sm" onClick={() => void saveValidationDraft()} disabled={savingDraft}>
                  {t('validation.exportDraft')}
                </button>
                <button className="icon-button" aria-label={t('workspace.close')} onClick={() => setValidation(null)}>
                  <CloseIcon size={14} />
                </button>
              </div>
            );
          })()}
          {view === 'workspace' && pages.length > 0 && (
            <WorkspaceView
              key={workspaceGeneration.current}
              history={history.current}
              getWorkspaceGeneration={() => workspaceGeneration.current}
              prepareWorkspaceSnapshot={prepareWorkspaceSnapshot}
              embeddedDropRef={embeddedDropRef}
              captureValidationContext={captureValidationContext}
              checkPreviewValidation={checkPreviewValidation}
              validationIssues={validationIssues}
              pendingFocusTarget={pendingFocusTarget}
              onValidationFocused={() => setPendingFocusTarget(null)}
              pages={pages}
              activePageId={activePageId}
              groupNotes={groupNotes}
              fitImageOnOpen={preferences.fitImageOnOpen}
              defaultTool={preferences.defaultTool}
              shortcuts={preferences.shortcuts}
              exportAction={preferences.workspaceExportAction}
              onChangeExportAction={(workspaceExportAction) => void handleSaveSettingsPatch({ workspaceExportAction })}
              onCapture={() => void handleCaptureStart()}
              onAddPageCapture={() => void handleCaptureStart(true)}
              onClose={closeWorkspace}
              onSelectPage={selectPage}
              onRemovePage={removePage}
              onFavoritePage={favoritePage}
              onChangePage={changePage}
              onReorderPage={reorderPage}
              onUpdatePages={(update) => setPages((prev) => {
                const next = update(prev);
                if (next !== prev) reportWorkspaceChange();
                return next;
              })}
              onUpdateGroupNotes={(update) => {
                reportWorkspaceChange();
                setGroupNotes(update);
              }}
              onOpenFiles={openFiles}
              onPasteImage={() => void pasteImage(true)}
              onViewShortcut={handleViewShortcut}
              onAnalyze={canAnalyze ? () => setView('analysis') : undefined}
              onToast={notify}
            />
          )}
          {view !== 'workspace' && (
            <div className="page-sheet">
              {canAnalyze && (view === 'analysis' || backToAnalysis) && (
                <div hidden={view !== 'analysis'}>
                  <AnalysisView
                    key={workspaceGeneration.current}
                    pages={pages}
                    groupNotes={groupNotes}
                    provider={analysisProvider}
                    providers={analysisProviders}
                    onChangeProvider={(id) => void handleSaveProviders(id)}
                    hasDesktopPages={hasDesktopPages}
                    captureValidationContext={captureValidationContext}
                    checkPreviewValidation={checkPreviewValidation}
                    onOpenProviders={() => {
                      setBackToAnalysis(true);
                      setSettingsTab('labs');
                      setView('settings');
                    }}
                    onBack={() => {
                      setBackToAnalysis(false);
                      setView('workspace');
                    }}
                    onToast={notify}
                  />
                </div>
              )}
              {view === 'settings' && (
                <SettingsView
                  activeTab={settingsTab}
                  onChangeTab={setSettingsTab}
                  onBack={() => setView(backToAnalysis ? 'analysis' : 'workspace')}
                  backLabel={t(backToAnalysis ? "analysis.backToAnalysis" : "settings.backToWorkspace")}
                  isDark={isDark}
                  theme={theme}
                  onChangeTheme={handleChangeTheme}
                  preferences={isDesktopWebView() ? preferences : {
                    ...preferences,
                    trayActions: previewDefaults.trayActions,
                    shortcutDefinitions: previewDefaults.shortcutDefinitions,
                  }}
                  onSavePatch={handleSaveSettingsPatch}
                  onResetShortcuts={handleResetShortcuts}
                  onResetDefaults={handleResetDefaults}
                  updateStatus={updateStatus}
                  onUpdateStatus={setUpdateStatus}
                  updateProgress={updateProgress}
                  diagnosticsInfo={diagnosticsInfo}
                  onUpdateDiagnosticsInfo={setDiagnosticsInfo}
                  doctor={isDesktopWebView() ? doctor : initialDoctorSnapshot(t)}
                  skillsState={skillsState}
                  syncingSkills={syncingSkills}
                  onRefreshSkills={handleRefreshSkills}
                  onSyncSkills={handleSyncSkills}
                  desktopConnected={desktopConnected}
                  providers={visibleProviders}
                  defaultProviderId={defaultProviderId}
                  onSaveProviders={handleSaveProviders}
                  onTestProvider={handleTestProvider}
                  onToast={notify}
                />
              )}
            </div>
          )}
        </main>

        {toast && (
          <div className="toast" role="status">
            <span>{toast}</span>
            <button className="icon-button" aria-label={t("app.dismissNotification")} onClick={() => setToast('')}>
              <CloseIcon size={14} />
            </button>
          </div>
        )}
      </div>
    </I18nProvider>
  );
}
