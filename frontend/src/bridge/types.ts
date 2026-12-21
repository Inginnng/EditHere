export type BridgeMode = 'desktop-webview' | 'web-agent' | 'mcp-app' | 'preview-shell';
export type ViewId = 'workspace' | 'analysis' | 'settings';
export type SettingsTabId = 'general' | 'shortcuts' | 'capture' | 'labs' | 'diagnostics';
export type ThemeMode = 'light' | 'dark' | 'system';
export type LanguageCode = 'system' | 'zh_CN' | 'zh_TW' | 'en';
export type OcrLanguageCode = 'system' | 'zh_CN' | 'en';
export type UpdateSourceId = 'auto' | 'atomgit' | 'github' | 'gitee';
export type ToolMode = 'select' | 'pan' | 'smart' | 'point' | 'box' | 'brush' | 'explode' | 'mosaic' | 'crop';
export type AnnotationKind = 'region' | 'point' | 'global';

export interface MosaicRegion {
  id: string;
  rect: PixelRect;
  style: 'pixelate' | 'blur';
  strength: number;
  layer?: 'pre-explode' | 'post-explode';
}

export interface BrushStroke {
  id: string;
  points: PixelPoint[];
  color: string;
  width: number;
  opacity?: number;
  layer?: MosaicRegion['layer'];
}

export interface PixelRect {
  x1: number;
  y1: number;
  x2: number;
  y2: number;
}

export interface PixelPoint {
  x: number;
  y: number;
}

export interface EmbeddedImage {
  id: string;
  name: string;
  mimeType: 'image/png' | 'image/jpeg' | 'image/webp' | 'image/gif' | 'image/bmp';
  naturalWidth: number;
  naturalHeight: number;
  rect: PixelRect;
  sourceRect?: PixelRect;
  sourcePath?: string;
  rotation?: number;
  dataUrl: string;
}

export interface ExplodeBlock {
  id: string;
  source: PixelRect;
  dest: PixelRect;
  manual?: boolean;
}

export interface AnnotationItem {
  id: string;
  number: number;
  kind: AnnotationKind;
  text: string;
  rect?: PixelRect;
  point?: PixelPoint;
  blockId?: string;
  embeddedImageId?: string;
  // A native movement card can retain OCR after the offset rounds to zero.
  movementCard?: boolean;
  movement?: {
    source: PixelRect;
    rect: PixelRect;
    dx: number;
    dy: number;
    scaleX?: number;
    scaleY?: number;
  };
  parent?: { source: PixelRect; confirmed: boolean } | null;
  ocrtext?: string;
}

export interface GroupNote {
  id: string;
  number: number;
  text: string;
}

export interface VideoState {
  generation: number;
  positionMs: number;
  durationMs: number;
  playing: boolean;
  seeking: boolean;
  available: boolean;
}

export interface GalleryPage {
  id: string;
  name: string;
  routeHint: string;
  width: number;
  height: number;
  sceneId?: 'home' | 'inventory' | 'settings';
  imageUrl?: string;
  imageBytes?: number;
  isVideo?: boolean;
  timestampUs?: number;
  favorite?: boolean;
  blocks: ExplodeBlock[];
  // An empty list is authoritative after detection or dismissing the last suggestion.
  blocksDetected?: boolean;
  annotations: AnnotationItem[];
  mosaics?: MosaicRegion[];
  brushStrokes?: BrushStroke[];
  embeddedImages?: EmbeddedImage[];
}

export interface ProviderPreset {
  id: string;
  name: string;
  company: string;
  model: string;
  endpoint: string;
  protocol: string;
  docs: string;
  regional?: boolean;
}

export interface ProviderConfig {
  id: string;
  presetId: string;
  name: string;
  model: string;
  endpoint: string;
  protocol: string;
  key: string;
  keyPreview?: string;
  keyEdited?: boolean;
  region: string;
  timeout: string;
  note: string;
  saved: boolean;
}

export type ShortcutScope = 'global' | 'capture' | 'pin' | 'workspace';

export interface ShortcutDefinitionItem {
  id: string;
  label: string;
  global: boolean;
  scope: ShortcutScope;
  defaultKey: string;
}

export interface TrayActionDefinitionItem {
  id: string;
  label: string;
}

export type WorkspaceExportAction = 'annotated' | 'original' | 'text' | 'project';

export interface GeneralPreferences {
  language: LanguageCode;
  effectiveLanguage?: Exclude<LanguageCode, 'system'>;
  ocrLanguage: OcrLanguageCode;
  captureOnStartup: boolean;
  launchAtLogin: boolean;
  launchAtLoginNotice: string;
  fitImageOnOpen: boolean;
  confirmBeforeDiscard: boolean;
  aiAnalysisEnabled: boolean;
  defaultTool: number;
  traySingleClick: string;
  trayDoubleClick: string;
  trayActions: TrayActionDefinitionItem[];
  includeCoordinates: boolean;
  includeOcr: boolean;
  includeRecognizedText: boolean;
  includeWindowTitle: boolean;
  exportMode: 'file' | 'embedded' | 'none';
  copyJsonTextWithImage: boolean;
  workspaceExportAction: WorkspaceExportAction;
  captureShadow: boolean;
  captureCornerRadius: number;
  feedbackDir: string;
  scrollAxis: 'vertical' | 'horizontal';
  scrollAutoCrop: boolean;
  scrollUltraLong: boolean;
  checkUpdatesOnStartup: boolean;
  autoSyncSkills: boolean;
  showInstalledSkillsOnly: boolean;
  updateSource: UpdateSourceId;
  shortcuts: Record<string, string>;
  shortcutDefinitions: ShortcutDefinitionItem[];
}

export interface DiagnosticsInfo {
  directory: string;
  fileCount: number;
  lastError: string;
}

export interface UpdateCheckResult {
  rateLimited?: boolean;
  updateSource?: UpdateSourceId;
  status: 'available' | 'upToDate' | 'failed';
  tagName?: string;
  currentVersion?: string;
  url?: string;
  message?: string;
  canInstall?: boolean;
}

export interface UpdateProgress {
  phase: 'idle' | 'downloading' | 'preparing';
  received?: number;
  total?: number;
  message?: string;
}

export interface DoctorSnapshot {
  activeRoute: 'desktop' | 'web';
  desktopVersion: string;
  nodeVersion: string;
  unifiedMcpSnippet: string;
  checks: Array<{
    id: string;
    label: string;
    detail: string;
    status: 'ok' | 'warn';
  }>;
}

export interface EditHereBridge {
  readonly mode: BridgeMode;
  submitAgentSession(payload: unknown): Promise<{ ok: boolean; message: string }>;
  cancelAgentSession(): Promise<{ ok: boolean; message: string }>;
  getDoctorSnapshot(): Promise<DoctorSnapshot>;
}

export type SkillSyncStatus =
  | 'not-installed'
  | 'legacy'
  | 'outdated'
  | 'path-stale'
  | 'up-to-date'
  | 'newer';

export interface SkillHostStatus {
  id: string;
  name: string;
  hostRoot: string;
  skillDir: string;
  hostPresent: boolean;
  installed: boolean;
  installedVersion: string;
  status: SkillSyncStatus;
  recordedCliPath?: string;
  recordedMcpPath?: string;
  otherVariants?: string[];
}

export interface SkillSyncState {
  bundledSkillVersion: string;
  minCompatibleSkillVersion: string;
  appVersion: string;
  sourceAvailable: boolean;
  sourceSkillDir: string;
  cliPath: string;
  unifiedCliPath: string;
  unifiedMcpPath: string;
  detectedCount?: number;
  installedCount: number;
  outdatedCount: number;
  hosts: SkillHostStatus[];
}

export interface SkillSyncActionResult {
  id: string;
  name: string;
  destination: string;
  state: 'installed' | 'updated' | 'up-to-date' | 'skipped-newer' | 'skipped-not-installed' | 'failed';
  fromVersion?: string;
  toVersion?: string;
  error?: string;
}
