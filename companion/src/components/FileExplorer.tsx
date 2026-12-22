import { useEffect, useMemo, useRef, useState } from 'react';
import { DndProvider } from 'react-dnd';
import { HTML5Backend } from 'react-dnd-html5-backend';
import {
  ChonkyActions, ChonkyIconName, FullFileBrowser, defineFileAction,
  type FileActionHandler, type FileData,
} from 'chonky2';
import { logControlClick, useStore } from '../store';
import {
  copyNetworkFileToCard, copyUnitFile, deleteNetworkServer, deleteToTrash,
  discoverNetworkServers, inspectKitOrSxq, listFiles, listInternalFiles,
  listNetworkFiles, listNetworkServers, listSnapshots, listTrash, mkdirUnit,
  moveUnitFile, networkDownloadUrl, renameUnitFile, restoreFromTrash,
  restoreSnapshot, saveNetworkServer, uploadFileWithProgress,
  type DiscoveredServer, type NetworkProtocol, type SavedNetworkServer,
  type UnitFileEntry,
} from '../api';
import { KitButton, KitDialog } from './kit';

/** 0.3.59 File page: Chonky2 (MIT) dark explorer over the unit service.
 * Chonky2 is controlled: it draws breadcrumbs/Back/Forward/Up, search,
 * sort (name/size/Modified), list/grid, multi-select, context menu,
 * keyboard and drag-and-drop; every data change arrives here as a file
 * action and goes to the existing service APIs. SMB/AFP tabs are
 * read-only (browse, download, copy to card). */

type Tab = 'card' | 'internal' | 'smb' | 'afp';
type LocalRoot = 'card' | 'internal';

const KIT_EXTS = ['.xpm', '.xpj', '.xpn'];
const AUDIO_EXTS = ['.wav', '.mp3', '.ogg', '.flac', '.m4a', '.aif', '.aiff'];
const extOf = (name: string) => {
  const i = name.lastIndexOf('.');
  return i >= 0 ? name.slice(i).toLowerCase() : '';
};
const joinPath = (dir: string, name: string) => (dir ? `${dir}/${name}` : name);

/** Protected system folders: never rename/move/copy/trash (as before). */
function isProtectedSystemFolder(name: string, parentPath: string): boolean {
  const low = name.toLowerCase();
  if (low === 'trash') return true;
  if (!parentPath && (low === 'autorun' || low === 'wingmanqol' || low === 'settings')) return true;
  return false;
}

const fmtSize = (n?: number) => {
  if (n === undefined) return '—';
  if (n < 1024) return `${n} B`;
  const units = ['KB', 'MB', 'GB', 'TB'];
  let v = n / 1024; let u = 0;
  while (v >= 1024 && u < units.length - 1) { v /= 1024; u += 1; }
  return `${v.toFixed(v >= 100 ? 0 : 1)} ${units[u]}`;
};
const fmtModified = (epochSec?: number) =>
  epochSec ? new Date(epochSec * 1000).toLocaleString() : '—';

// Custom actions (real defineFileAction API). Rename opens the Wingman
// confirm dialog instead of Chonky inline rename, keeping F2.
const InspectKitAction = defineFileAction({
  id: 'wingman_inspect_kit',
  requiresSelection: true,
  fileFilter: (f) => Boolean(f && !f.isDir && KIT_EXTS.includes(extOf(f.name))),
  button: { name: 'Inspect Kit', toolbar: true, contextMenu: true, group: 'Actions', icon: ChonkyIconName.info },
});
const RenameDialogAction = defineFileAction({
  id: 'wingman_rename',
  requiresSelection: true,
  hotkeys: ['f2'],
  fileFilter: (f) => Boolean(f && !f.wingmanProtected),
  button: { name: 'Rename…', toolbar: true, contextMenu: true, group: 'Actions', icon: ChonkyIconName.rename },
});
const CopyDialogAction = defineFileAction({
  id: 'wingman_copy_to',
  requiresSelection: true,
  fileFilter: (f) => Boolean(f && !f.wingmanProtected),
  button: { name: 'Copy to…', toolbar: true, contextMenu: true, group: 'Actions', icon: ChonkyIconName.copy },
});
const MoveDialogAction = defineFileAction({
  id: 'wingman_move_to',
  requiresSelection: true,
  fileFilter: (f) => Boolean(f && !f.wingmanProtected),
  button: { name: 'Move to…', toolbar: true, contextMenu: true, group: 'Actions', icon: ChonkyIconName.cut },
});
const CopyToCardAction = defineFileAction({
  id: 'wingman_copy_to_card',
  requiresSelection: true,
  button: { name: 'Copy to card…', toolbar: true, contextMenu: true, group: 'Actions', icon: ChonkyIconName.download },
});

interface UploadItem {
  id: number; name: string; size: number; sent: number;
  status: 'queued' | 'uploading' | 'done' | 'error' | 'cancelled';
  error?: string;
}

type FileDialog =
  | { kind: 'trash'; items: { full: string; name: string; isDir: boolean }[] }
  | { kind: 'rename'; full: string; name: string; isDir: boolean }
  | { kind: 'copy' | 'move'; full: string; name: string }
  | { kind: 'batchCopy' | 'batchMove'; items: { full: string; name: string }[]; destDir: string }
  | { kind: 'mkdir' }
  | { kind: 'restore'; id: string; originalPath: string }
  | { kind: 'restoreSnapshot'; name: string }
  | { kind: 'uploadOverwrite'; files: File[]; destDir: string; conflicts: string[] }
  | { kind: 'copyToCard'; full: string; name: string; isDir: boolean }
  | { kind: 'deleteServer'; server: SavedNetworkServer }
  | null;

export function FileExplorerPanel() {
  const state = useStore((s) => s.state);
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);

  const [tab, setTab] = useState<Tab>('card');
  const [path, setPath] = useState('');
  const [entries, setEntries] = useState<UnitFileEntry[]>([]);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState('');
  const [hideSystem, setHideSystem] = useState(true);
  const [selectedIds, setSelectedIds] = useState<string[]>([]);
  const [trash, setTrash] = useState<Record<string, unknown>[]>([]);
  const [snapshots, setSnapshots] = useState<Record<string, unknown>[]>([]);
  const [dialog, setDialog] = useState<FileDialog>(null);
  const [dialogInput, setDialogInput] = useState('');
  const [dialogOverwrite, setDialogOverwrite] = useState(false);
  const [inspectResult, setInspectResult] = useState<Record<string, unknown> | null>(null);
  const [dropActive, setDropActive] = useState(false);

  // Network (SMB/AFP, read-only)
  const [servers, setServers] = useState<SavedNetworkServer[]>([]);
  const [discovered, setDiscovered] = useState<DiscoveredServer[]>([]);
  const [discovering, setDiscovering] = useState(false);
  const [activeServer, setActiveServer] = useState<SavedNetworkServer | null>(null);
  const [serverForm, setServerForm] = useState({ name: '', host: '', share: '', username: '', password: '' });

  // Upload queue (card/internal)
  const [uploads, setUploads] = useState<UploadItem[]>([]);
  const uploadPending = useRef<{ id: number; file: File; destDir: string; root: LocalRoot }[]>([]);
  const uploadAbort = useRef(new Map<number, () => void>());
  const pathRef = useRef('');
  const uploadSeq = useRef(0);
  const uploadRunning = useRef(false);
  const fileInputRef = useRef<HTMLInputElement>(null);
  const refreshSeq = useRef(0);

  const isNetwork = tab === 'smb' || tab === 'afp';
  const protocol: NetworkProtocol = tab === 'afp' ? 'afp' : 'smb';
  const localRoot: LocalRoot = tab === 'internal' ? 'internal' : 'card';
  const browsing = !isNetwork || activeServer !== null;

  const openDialog = (d: FileDialog, input = '') => {
    setDialogInput(input); setDialogOverwrite(false); setDialog(d);
  };

  const refresh = async (p: string, opts?: { tab?: Tab; server?: SavedNetworkServer | null }) => {
    const which = opts?.tab ?? tab;
    const server = opts && 'server' in opts ? opts.server : activeServer;
    const seq = ++refreshSeq.current;
    pathRef.current = p;
    setPath(p); setError(''); setSelectedIds([]);
    if ((which === 'smb' || which === 'afp') && !server) { setEntries([]); return; }
    setLoading(true);
    try {
      const list = which === 'card' ? await listFiles(unitUrl, p)
        : which === 'internal' ? await listInternalFiles(unitUrl, p)
          : await listNetworkFiles(unitUrl, (server as SavedNetworkServer).id, p);
      if (seq !== refreshSeq.current) return;
      setEntries(list);
      const tr = await listTrash(unitUrl).catch(() => ({ items: [] }));
      if (seq === refreshSeq.current) setTrash(Array.isArray(tr.items) ? (tr.items as Record<string, unknown>[]) : []);
      const sn = await listSnapshots(unitUrl).catch(() => ({ snapshots: [] }));
      if (seq === refreshSeq.current) setSnapshots(Array.isArray(sn.snapshots) ? (sn.snapshots as Record<string, unknown>[]) : []);
    } catch (e) {
      if (seq === refreshSeq.current) { setEntries([]); setError(e instanceof Error ? e.message : 'list failed'); }
    } finally {
      if (seq === refreshSeq.current) setLoading(false);
    }
  };

  const loadServers = async () => {
    try { setServers(await listNetworkServers(unitUrl)); }
    catch (e) { setError(e instanceof Error ? e.message : 'server list failed'); }
  };

  useEffect(() => {
    setActiveServer(null); setDiscovered([]); setInspectResult(null);
    setServerForm((f) => ({ ...f, password: '' }));
    void refresh('', { tab, server: null });
    if (tab === 'smb' || tab === 'afp') void loadServers();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [unitUrl, tab]);

  const shown = useMemo(() => entries.filter((e) =>
    isNetwork || !hideSystem
    || (!e.name.startsWith('.') && e.name !== 'autorun' && e.name !== 'autorun.sh' && e.name !== 'System')),
  [entries, hideSystem, isNetwork]);

  const files: FileData[] = useMemo(() => shown.map((e) => {
    const protectedDir = !isNetwork && e.directory && isProtectedSystemFolder(e.name, path);
    return {
      id: joinPath(path, e.name),
      name: e.name,
      isDir: e.directory,
      size: e.directory ? undefined : e.size,
      modDate: e.modified ? new Date(e.modified * 1000) : undefined,
      renamable: !isNetwork && !protectedDir,
      draggable: !isNetwork && !protectedDir,
      droppable: e.directory && !isNetwork && !protectedDir,
      wingmanProtected: protectedDir,
    };
  }), [shown, path, isNetwork]);

  const rootLabel = tab === 'card' ? 'Card' : tab === 'internal' ? 'Internal'
    : activeServer ? `${activeServer.name || activeServer.host}${activeServer.share ? `/${activeServer.share}` : ''}`
      : tab.toUpperCase();
  const folderChain: FileData[] = useMemo(() => {
    const chain: FileData[] = [{ id: '', name: rootLabel, isDir: true, droppable: !isNetwork }];
    let acc = '';
    for (const part of path.split('/').filter(Boolean)) {
      acc = joinPath(acc, part);
      chain.push({ id: acc, name: part, isDir: true, droppable: !isNetwork });
    }
    return chain;
  }, [path, rootLabel, isNetwork]);

  const selectedEntries = selectedIds
    .map((id) => entries.find((e) => joinPath(path, e.name) === id))
    .filter((e): e is UnitFileEntry => Boolean(e));
  const preview = selectedEntries[0];
  const previewFull = preview ? joinPath(path, preview.name) : '';
  const previewProtected = Boolean(preview && !isNetwork && preview.directory
    && isProtectedSystemFolder(preview.name, path));

  const downloadUrlFor = (full: string) => {
    const base = unitUrl.replace(/\/+$/, '');
    if (isNetwork && activeServer) return networkDownloadUrl(unitUrl, activeServer.id, full);
    return tab === 'internal'
      ? `${base}/api/files/internal/download?path=${encodeURIComponent(full)}`
      : `${base}/api/files/download?path=${encodeURIComponent(full)}`;
  };
  const triggerDownload = (full: string) => {
    const a = document.createElement('a');
    a.href = downloadUrlFor(full); a.download = '';
    document.body.appendChild(a); a.click(); a.remove();
  };

  // ---- upload queue ----
  const runUploadQueue = async () => {
    if (uploadRunning.current) return;
    uploadRunning.current = true;
    try {
      for (;;) {
        const job = uploadPending.current.shift();
        if (!job) break;
        setUploads((items) => items.map((i) => i.id === job.id ? { ...i, status: 'uploading' } : i));
        const dest = joinPath(job.destDir, job.file.name);
        const { promise, abort } = uploadFileWithProgress(unitUrl, job.root, dest, job.file,
          (sent) => setUploads((items) => items.map((i) => i.id === job.id ? { ...i, sent } : i)));
        uploadAbort.current.set(job.id, abort);
        try {
          await promise;
          setUploads((items) => items.map((i) => i.id === job.id ? { ...i, status: 'done', sent: i.size } : i));
          note(`Uploaded ${dest} (${job.file.size} bytes).`);
        } catch (e) {
          const msg = e instanceof Error ? e.message : 'upload failed';
          setUploads((items) => items.map((i) => i.id === job.id
            ? { ...i, status: msg === 'Upload cancelled' ? 'cancelled' : 'error', error: msg } : i));
          if (msg !== 'Upload cancelled') setError(msg);
        } finally {
          uploadAbort.current.delete(job.id);
        }
      }
    } finally {
      uploadRunning.current = false;
      void refresh(pathRef.current);
    }
  };

  const queueUploads = (list: File[], destDir: string) => {
    const items: UploadItem[] = list.map((file) => {
      const id = ++uploadSeq.current;
      uploadPending.current.push({ id, file, destDir, root: localRoot });
      return { id, name: file.name, size: file.size, sent: 0, status: 'queued' as const };
    });
    setUploads((prev) => [...prev.filter((i) => i.status === 'queued' || i.status === 'uploading'), ...items]);
    void runUploadQueue();
  };

  /** Confirm overwrite against the destination listing before uploading. */
  const startUpload = async (list: File[], destDir: string) => {
    if (list.length === 0 || isNetwork) return;
    let existing: string[] = [];
    try {
      const listing = destDir === path ? entries
        : localRoot === 'card' ? await listFiles(unitUrl, destDir) : await listInternalFiles(unitUrl, destDir);
      existing = listing.map((e) => e.name);
    } catch { existing = []; }
    const conflicts = list.map((f) => f.name).filter((n) => existing.includes(n));
    if (conflicts.length > 0) openDialog({ kind: 'uploadOverwrite', files: list, destDir, conflicts });
    else queueUploads(list, destDir);
  };

  const cancelUpload = (id: number) => {
    const abort = uploadAbort.current.get(id);
    if (abort) abort();
    else {
      uploadPending.current = uploadPending.current.filter((j) => j.id !== id);
      setUploads((items) => items.map((i) => i.id === id ? { ...i, status: 'cancelled' } : i));
    }
  };

  // ---- batch helpers ----
  const runBatch = async (label: string, ops: (() => Promise<unknown>)[]) => {
    const failures: string[] = [];
    for (const op of ops) {
      try { await op(); } catch (e) { failures.push(e instanceof Error ? e.message : String(e)); }
    }
    if (failures.length) setError(`${label}: ${failures.join('; ')}`);
    else note(`${label}: done (${ops.length}).`);
    void refresh(path);
  };

  const trashItems = (items: { full: string; name: string; isDir: boolean }[]) => {
    const blocked = items.filter((i) => i.isDir && isProtectedSystemFolder(i.name, path));
    if (blocked.length) {
      setError(`Protected system folder cannot be trashed: ${blocked.map((i) => i.name).join(', ')}`);
      return;
    }
    openDialog({ kind: 'trash', items });
  };

  const inspectKit = (full: string) => {
    logControlClick('file-inspect-kit', 'dfos');
    void inspectKitOrSxq(unitUrl, localRoot, full).then(setInspectResult)
      .catch((e) => setError(e instanceof Error ? e.message : 'inspect failed'));
  };

  // ---- Chonky action handler (real ids/payloads per chonky2 types) ----
  const handleFileAction = ((data: {
    id: string;
    payload?: Record<string, unknown>;
    state?: { selectedFilesForAction?: FileData[] };
  }) => {
    const selected = data.state?.selectedFilesForAction ?? [];
    const payload = data.payload ?? {};
    switch (data.id) {
      case ChonkyActions.OpenFiles.id: {
        const target = (payload.targetFile as FileData | undefined)
          ?? (payload.files as FileData[] | undefined)?.[0];
        if (!target) return;
        if (target.isDir) void refresh(target.id);
        else setSelectedIds([target.id]);
        return;
      }
      case ChonkyActions.ChangeSelection.id:
        setSelectedIds([...(payload.selection as Set<string>)]);
        return;
      case ChonkyActions.MoveFiles.id: {
        if (isNetwork) return;
        const destDir = (payload.destination as FileData).id;
        const items = (payload.files as FileData[]).map((f) => ({ full: f.id, name: f.name }));
        if (items.some((i) => joinPath(destDir, i.name) === i.full)) return;
        openDialog({ kind: 'batchMove', items, destDir });
        return;
      }
      case ChonkyActions.CopyFilesTo.id: {
        if (isNetwork) return;
        const destDir = (payload.destination as FileData).id;
        const items = (payload.files as FileData[]).map((f) => ({ full: f.id, name: f.name }));
        openDialog({ kind: 'batchCopy', items, destDir });
        return;
      }
      case ChonkyActions.DropFiles.id:
        if (!isNetwork) void startUpload(payload.files as File[], (payload.destination as FileData).id);
        return;
      case ChonkyActions.UploadFiles.id:
        fileInputRef.current?.click();
        return;
      case ChonkyActions.CreateFolder.id:
        openDialog({ kind: 'mkdir' }, 'New Folder');
        return;
      case ChonkyActions.DownloadFiles.id:
        selected.filter((f) => !f.isDir).forEach((f) => triggerDownload(f.id));
        if (selected.some((f) => f.isDir)) setError('Folders cannot be downloaded; select files, or copy the folder to card first.');
        return;
      case ChonkyActions.DeleteFiles.id:
        if (!isNetwork) trashItems(selected.map((f) => ({ full: f.id, name: f.name, isDir: Boolean(f.isDir) })));
        return;
      case InspectKitAction.id:
        if (selected[0]) inspectKit(selected[0].id);
        return;
      case RenameDialogAction.id:
        if (selected[0]) openDialog(
          { kind: 'rename', full: selected[0].id, name: selected[0].name, isDir: Boolean(selected[0].isDir) },
          selected[0].name);
        return;
      case CopyDialogAction.id:
        if (selected[0]) openDialog({ kind: 'copy', full: selected[0].id, name: selected[0].name }, `${selected[0].id}.copy`);
        return;
      case MoveDialogAction.id:
        if (selected[0]) openDialog({ kind: 'move', full: selected[0].id, name: selected[0].name }, selected[0].id);
        return;
      case CopyToCardAction.id:
        if (selected[0]) openDialog(
          { kind: 'copyToCard', full: selected[0].id, name: selected[0].name, isDir: Boolean(selected[0].isDir) },
          selected[0].name);
        return;
      default:
        return; // selection/sort/view/search/history handled by Chonky itself
    }
  }) as FileActionHandler;

  const fileActions = isNetwork
    ? [ChonkyActions.DownloadFiles, CopyToCardAction]
    : [
      ChonkyActions.CreateFolder, ChonkyActions.UploadFiles, ChonkyActions.DownloadFiles,
      ChonkyActions.CopyFiles, ChonkyActions.CutFiles, ChonkyActions.PasteFiles,
      ChonkyActions.DeleteFiles, RenameDialogAction, CopyDialogAction, MoveDialogAction,
      InspectKitAction,
    ];

  const confirmDialog = () => {
    const d = dialog;
    if (!d) return;
    setDialog(null);
    switch (d.kind) {
      case 'trash':
        logControlClick('file-trash', 'dfos');
        void runBatch('Move to Trash', d.items.map((i) => () => deleteToTrash(unitUrl, localRoot, i.full)));
        return;
      case 'rename': {
        const next = dialogInput.trim();
        if (!next || next === d.name) return;
        logControlClick('file-rename', 'dfos');
        void renameUnitFile(unitUrl, localRoot, d.full, next).then(() => void refresh(path))
          .catch((e) => setError(e instanceof Error ? e.message : 'rename failed'));
        return;
      }
      case 'copy':
      case 'move': {
        const dst = dialogInput.trim();
        if (!dst || dst === d.full) return;
        logControlClick(d.kind === 'copy' ? 'file-copy' : 'file-move', 'dfos');
        const op = d.kind === 'copy'
          ? copyUnitFile(unitUrl, localRoot, d.full, dst, dialogOverwrite)
          : moveUnitFile(unitUrl, localRoot, d.full, dst, dialogOverwrite);
        void op.then(() => void refresh(path))
          .catch((e) => setError(e instanceof Error ? e.message : `${d.kind} failed`));
        return;
      }
      case 'batchCopy':
      case 'batchMove': {
        const move = d.kind === 'batchMove';
        logControlClick(move ? 'file-drag-move' : 'file-paste-copy', 'dfos');
        void runBatch(move ? 'Move' : 'Copy', d.items.map((i) => () => move
          ? moveUnitFile(unitUrl, localRoot, i.full, joinPath(d.destDir, i.name), dialogOverwrite)
          : copyUnitFile(unitUrl, localRoot, i.full, joinPath(d.destDir, i.name), dialogOverwrite)));
        return;
      }
      case 'mkdir': {
        const name = dialogInput.trim();
        if (!name) return;
        logControlClick('file-mkdir', 'dfos');
        void mkdirUnit(unitUrl, localRoot, joinPath(path, name)).then(() => void refresh(path))
          .catch((e) => setError(e instanceof Error ? e.message : 'mkdir failed'));
        return;
      }
      case 'restore':
        logControlClick('file-trash-restore', 'dfos');
        void restoreFromTrash(unitUrl, d.id, dialogOverwrite).then(() => void refresh(path))
          .catch((e) => setError(e instanceof Error ? e.message : 'restore failed'));
        return;
      case 'restoreSnapshot':
        logControlClick('file-snapshot-restore', 'sampqol');
        void restoreSnapshot(unitUrl, d.name)
          .then((r) => { note(`Restored snapshot to ${String(r.restoredPath)}`); void refresh(path); })
          .catch((e) => setError(e instanceof Error ? e.message : 'snapshot restore failed'));
        return;
      case 'uploadOverwrite':
        queueUploads(d.files, d.destDir);
        return;
      case 'copyToCard': {
        if (!activeServer) return;
        const destPath = dialogInput.trim();
        if (!destPath) return;
        logControlClick('file-network-copy-to-card', 'dfos');
        void copyNetworkFileToCard(unitUrl, activeServer.id, d.full, destPath, dialogOverwrite)
          .then(() => note(`Copied ${d.name} to card: ${destPath}`))
          .catch((e) => setError(e instanceof Error ? e.message : 'copy to card failed'));
        return;
      }
      case 'deleteServer':
        void deleteNetworkServer(unitUrl, d.server.id).then(() => {
          if (activeServer?.id === d.server.id) { setActiveServer(null); void refresh('', { server: null }); }
          void loadServers();
        }).catch((e) => setError(e instanceof Error ? e.message : 'delete server failed'));
        return;
      default:
        return;
    }
  };

  const dialogTitle = !dialog ? ''
    : dialog.kind === 'trash' ? `Move ${dialog.items.length === 1 ? `"${dialog.items[0].name}"` : `${dialog.items.length} items`} to Trash?`
      : dialog.kind === 'rename' ? `Rename "${dialog.name}"`
        : dialog.kind === 'copy' ? `Copy "${dialog.name}" to`
          : dialog.kind === 'move' ? `Move "${dialog.name}" to`
            : dialog.kind === 'batchMove' ? `Move ${dialog.items.length} item(s) to "${dialog.destDir || rootLabel}"?`
              : dialog.kind === 'batchCopy' ? `Copy ${dialog.items.length} item(s) to "${dialog.destDir || rootLabel}"?`
                : dialog.kind === 'mkdir' ? 'New folder'
                  : dialog.kind === 'restore' ? `Restore "${dialog.originalPath}" from Trash?`
                    : dialog.kind === 'restoreSnapshot' ? `Restore snapshot "${dialog.name}"?`
                      : dialog.kind === 'uploadOverwrite' ? 'Overwrite existing file(s)?'
                        : dialog.kind === 'copyToCard' ? `Copy "${dialog.name}" to card path`
                          : dialog.kind === 'deleteServer' ? `Delete saved server "${dialog.server.name || dialog.server.host}"?`
                            : '';

  const discover = async () => {
    setDiscovering(true); setError('');
    try { setDiscovered(await discoverNetworkServers(unitUrl, protocol)); }
    catch (e) { setError(e instanceof Error ? e.message : 'discover failed'); }
    finally { setDiscovering(false); }
  };

  const saveServer = async () => {
    const form = serverForm;
    setServerForm((f) => ({ ...f, password: '' })); // password leaves the form at once
    try {
      await saveNetworkServer(unitUrl, { protocol, ...form });
      note(`Saved ${protocol.toUpperCase()} server ${form.name || form.host}.`);
      await loadServers();
    } catch (e) { setError(e instanceof Error ? e.message : 'save server failed'); }
  };

  const connectServer = (server: SavedNetworkServer) => {
    setActiveServer(server); setInspectResult(null);
    void refresh('', { server });
  };

  const tabServers = servers.filter((s) => s.protocol === protocol);

  return (
    <DndProvider backend={HTML5Backend}>
    <section className="panel file-explorer" aria-label="File">
      <div className="panel-head"><h2>File — unit files</h2>
        <span className="muted">{browsing ? `${path || rootLabel} · ${shown.length} shown` : `${tab.toUpperCase()} servers`}
          {' '}· Trash ({trash.length}) · Snapshots ({snapshots.length})</span></div>

      <div className="row wrap">
        {(['card', 'internal', 'smb', 'afp'] as Tab[]).map((t) => (
          <button key={t} type="button" className={`src-sampqol toggle${tab === t ? ' on' : ''}`}
            onClick={() => setTab(t)}>
            {t === 'card' ? 'Card' : t === 'internal' ? 'Internal' : t.toUpperCase()}
          </button>
        ))}
        {!isNetwork && (
          <>
            <button type="button" className={`src-dfos toggle${hideSystem ? ' on' : ''}`}
              onClick={() => setHideSystem(!hideSystem)}>Hide autorun/system {hideSystem ? 'on' : 'off'}</button>
            <button type="button" className="src-dfos" onClick={() => fileInputRef.current?.click()}>Upload…</button>
          </>
        )}
        <button type="button" className="src-sampqol"
          onClick={() => { logControlClick('file-save-project', 'sampqol'); void command({ type: 'save_project' }, (s) => s); }}>
          Save Project (stock + sidecar)</button>
        <input ref={fileInputRef} type="file" multiple hidden aria-label="Upload files"
          onChange={(e) => {
            const list = e.target.files ? [...e.target.files] : [];
            e.target.value = '';
            void startUpload(list, path);
          }} />
      </div>

      {isNetwork && (
        <div className="file-explorer-network">
          <div className="row wrap">
            <button type="button" className="src-dfos" disabled={discovering} onClick={() => void discover()}>
              {discovering ? 'Discovering…' : `Discover ${tab.toUpperCase()} servers`}</button>
            {activeServer && (
              <>
                <span className="muted">Connected (read-only): {activeServer.name || activeServer.host}
                  {activeServer.share ? ` / ${activeServer.share}` : ''}</span>
                <button type="button" className="src-dfos" onClick={() => {
                  setActiveServer(null); void refresh('', { server: null });
                }}>Disconnect</button>
              </>
            )}
          </div>
          {discovered.length > 0 && (
            <ul className="file-list">
              {discovered.map((s) => (
                <li key={`${s.host}-${s.name}`} className="row wrap">
                  <span>{s.name || s.host} <small className="muted">{s.host}</small></span>
                  <button type="button" className="src-dfos" onClick={() =>
                    setServerForm((f) => ({ ...f, name: s.name || f.name, host: s.host }))}>Use</button>
                </li>
              ))}
            </ul>
          )}
          <form className="file-explorer-server-form" onSubmit={(e) => { e.preventDefault(); void saveServer(); }}>
            <input value={serverForm.name} placeholder="Name" aria-label="Server name"
              onChange={(e) => setServerForm({ ...serverForm, name: e.target.value })} />
            <input value={serverForm.host} placeholder="Host (name or IP)" aria-label="Server host" required
              onChange={(e) => setServerForm({ ...serverForm, host: e.target.value })} />
            <input value={serverForm.share} placeholder={tab === 'smb' ? 'Share' : 'Volume'} aria-label="Share or volume"
              onChange={(e) => setServerForm({ ...serverForm, share: e.target.value })} />
            <input value={serverForm.username} placeholder="Username" aria-label="Username" autoComplete="off"
              onChange={(e) => setServerForm({ ...serverForm, username: e.target.value })} />
            <input type="password" value={serverForm.password} placeholder="Password" aria-label="Password"
              autoComplete="new-password"
              onChange={(e) => setServerForm({ ...serverForm, password: e.target.value })} />
            <button type="submit" className="src-dfos" disabled={!serverForm.host.trim()}>Save server</button>
          </form>
          {tabServers.length > 0 && (
            <ul className="file-list">
              {tabServers.map((s) => (
                <li key={s.id} className="row wrap">
                  <span>{s.name || s.host} <small className="muted">
                    {s.host}{s.share ? `/${s.share}` : ''}{s.username ? ` · ${s.username}` : ''}
                    {s.hasPassword ? ' · password saved' : ' · no password'}</small></span>
                  <button type="button" className="src-sampqol" onClick={() => connectServer(s)}>Connect</button>
                  <button type="button" className="src-dfos danger"
                    onClick={() => openDialog({ kind: 'deleteServer', server: s })}>Delete saved server</button>
                </li>
              ))}
            </ul>
          )}
          <p className="muted">{tab.toUpperCase()} is read-only here: browse, download, or copy to card.
            No rename, move, delete or upload on the server.</p>
        </div>
      )}

      {error && <p className="muted file-explorer-error" role="alert">{error}</p>}

      {browsing && (
        <>
          {!isNetwork && (
            <div className={`file-explorer-dropzone${dropActive ? ' active' : ''}`}
              onDragOver={(e) => { e.preventDefault(); setDropActive(true); }}
              onDragLeave={() => setDropActive(false)}
              onDrop={(e) => {
                e.preventDefault(); setDropActive(false);
                void startUpload([...e.dataTransfer.files], path);
              }}>
              Drop files here to upload to {path || rootLabel}, or use Upload…
            </div>
          )}
          <div className="file-explorer-main">
            <div className="file-explorer-browser">
              <FullFileBrowser
                key={`${tab}-${activeServer?.id ?? ''}`}
                files={files}
                folderChain={folderChain}
                fileActions={fileActions}
                onFileAction={handleFileAction}
                darkMode
                loading={loading}
                disableDragAndDrop={isNetwork}
                disableDragAndDropProvider={true}
                defaultFileViewActionId={ChonkyActions.EnableListView.id}
                defaultSortActionId={ChonkyActions.SortFilesByName.id}
                i18n={{
                  messages: {
                    'chonky.fileList.dateColumn': 'Modified',
                    [`chonky.actions.${ChonkyActions.DeleteFiles.id}.button.name`]: 'Move to Trash',
                  },
                }}
              />
            </div>
            <aside className="file-explorer-preview" aria-label="Selected file">
              {preview ? (
                <>
                  <h3>{preview.name}</h3>
                  <dl>
                    <div><dt>Path</dt><dd><code>{previewFull}</code></dd></div>
                    <div><dt>Type</dt><dd>{preview.directory ? 'Folder' : (extOf(preview.name) || 'File')}</dd></div>
                    <div><dt>Size</dt><dd>{preview.directory ? '—' : fmtSize(preview.size)}</dd></div>
                    <div><dt>Modified</dt><dd>{fmtModified(preview.modified)}</dd></div>
                    {selectedEntries.length > 1 && (
                      <div><dt>Selected</dt><dd>{selectedEntries.length} items</dd></div>
                    )}
                  </dl>
                  {!preview.directory && AUDIO_EXTS.includes(extOf(preview.name)) && (
                    <audio key={previewFull} controls preload="none" src={downloadUrlFor(previewFull)} />
                  )}
                  <div className="file-explorer-preview-actions">
                    {!preview.directory && (
                      <a href={downloadUrlFor(previewFull)} download>Download</a>
                    )}
                    {isNetwork ? (
                      <button type="button" className="src-dfos" onClick={() =>
                        openDialog({ kind: 'copyToCard', full: previewFull, name: preview.name, isDir: preview.directory },
                          preview.name)}>Copy to card…</button>
                    ) : (
                      <>
                        {!previewProtected && (
                          <>
                            <button type="button" className="src-dfos" onClick={() =>
                              openDialog({ kind: 'rename', full: previewFull, name: preview.name, isDir: preview.directory },
                                preview.name)}>Rename…</button>
                            <button type="button" className="src-dfos" onClick={() =>
                              openDialog({ kind: 'copy', full: previewFull, name: preview.name }, `${previewFull}.copy`)}>Copy…</button>
                            <button type="button" className="src-dfos" onClick={() =>
                              openDialog({ kind: 'move', full: previewFull, name: preview.name }, previewFull)}>Move…</button>
                            <button type="button" className="src-dfos danger" onClick={() =>
                              trashItems(selectedEntries.map((e) => ({
                                full: joinPath(path, e.name), name: e.name, isDir: e.directory,
                              })))}>Trash{selectedEntries.length > 1 ? ` (${selectedEntries.length})` : ''}</button>
                          </>
                        )}
                        {previewProtected && <p className="muted">Protected system folder: cannot rename, move, copy or trash.</p>}
                        {!preview.directory && KIT_EXTS.includes(extOf(preview.name)) && (
                          <button type="button" className="src-dfos" onClick={() => inspectKit(previewFull)}>Inspect Kit</button>
                        )}
                      </>
                    )}
                  </div>
                  {inspectResult && (
                    <pre className="file-explorer-inspect">{JSON.stringify(inspectResult, null, 1).slice(0, 4000)}</pre>
                  )}
                </>
              ) : (
                <p className="muted">Select a file or folder to see its details here.</p>
              )}
            </aside>
          </div>
        </>
      )}

      {uploads.length > 0 && (
        <div className="file-explorer-uploads" aria-label="Upload queue">
          <div className="row wrap"><strong>Uploads</strong>
            <button type="button" className="src-dfos"
              onClick={() => setUploads((items) => items.filter((i) => i.status === 'queued' || i.status === 'uploading'))}>
              Clear finished</button></div>
          <ul className="file-list">
            {uploads.map((u) => (
              <li key={u.id} className="file-explorer-upload-row">
                <span>{u.name} <small className="muted">{fmtSize(u.sent)} / {fmtSize(u.size)} · {u.status}
                  {u.error && u.status === 'error' ? ` · ${u.error}` : ''}</small></span>
                <progress value={u.size ? u.sent : 0} max={u.size || 1} />
                {(u.status === 'queued' || u.status === 'uploading') && (
                  <button type="button" className="src-dfos danger" onClick={() => cancelUpload(u.id)}>Cancel</button>
                )}
              </li>
            ))}
          </ul>
        </div>
      )}

      {trash.length > 0 && (
        <div className="callout">
          <strong>Trash ({trash.length}) — restore anytime:</strong>
          <ul className="file-list">
            {trash.map((t) => (
              <li key={String(t.id)} className="row wrap">
                <span><code>{String(t.originalPath)}</code> · {String(t.itemCount)} items · {String(t.size)} bytes</span>
                <button type="button" className="src-dfos" onClick={() =>
                  openDialog({ kind: 'restore', id: String(t.id), originalPath: String(t.originalPath) })}>Restore</button>
              </li>
            ))}
          </ul>
        </div>
      )}
      {snapshots.length > 0 && (
        <div className="callout">
          <strong>Snapshots ({snapshots.length}):</strong>
          <ul className="file-list">
            {snapshots.slice(0, 8).map((s) => (
              <li key={String(s.name)} className="row wrap">
                <code>{String(s.name)}</code>
                <button type="button" className="src-sampqol" onClick={() =>
                  openDialog({ kind: 'restoreSnapshot', name: String(s.name) })}>Restore snapshot</button>
              </li>
            ))}
          </ul>
        </div>
      )}
      <p className="muted">Active jobs: {state.jobs.length}. Loaded project protected: <code>{state.loadedProjectPath || 'none'}</code>. Trash is never permanent.</p>

      <KitDialog open={Boolean(dialog)} title={dialogTitle} onClose={() => setDialog(null)}>
        {dialog?.kind === 'trash' && (
          <p className="muted">{dialog.items.map((i) => i.full).join(', ')} — moved to Trash, restore anytime.</p>
        )}
        {dialog?.kind === 'uploadOverwrite' && (
          <p className="muted">Already in {dialog.destDir || rootLabel}: {dialog.conflicts.join(', ')}.
            Uploading will overwrite {dialog.conflicts.length === 1 ? 'it' : 'them'}.</p>
        )}
        {(dialog?.kind === 'batchMove' || dialog?.kind === 'batchCopy') && (
          <p className="muted">{dialog.items.map((i) => i.name).join(', ')} → {dialog.destDir || rootLabel}</p>
        )}
        {(dialog?.kind === 'rename' || dialog?.kind === 'copy' || dialog?.kind === 'move'
          || dialog?.kind === 'mkdir' || dialog?.kind === 'copyToCard') && (
          <input type="text" autoFocus value={dialogInput}
            onChange={(e) => setDialogInput(e.target.value)}
            style={{ width: '100%', marginTop: 8 }} />
        )}
        {(dialog?.kind === 'copy' || dialog?.kind === 'move' || dialog?.kind === 'batchCopy'
          || dialog?.kind === 'batchMove' || dialog?.kind === 'restore' || dialog?.kind === 'copyToCard') && (
          <label className="inline" style={{ marginTop: 8 }}>
            <input type="checkbox" checked={dialogOverwrite}
              onChange={(e) => setDialogOverwrite(e.target.checked)} />
            Overwrite if destination exists
          </label>
        )}
        <div className="row" style={{ justifyContent: 'flex-end', gap: 8, marginTop: 12 }}>
          <KitButton variant="normal" onClick={() => setDialog(null)}>Cancel</KitButton>
          <KitButton
            variant={dialog?.kind === 'trash' || dialog?.kind === 'deleteServer' ? 'danger' : 'primary'}
            disabled={(dialog?.kind === 'rename' && (!dialogInput.trim() || dialogInput.trim() === dialog.name))
              || ((dialog?.kind === 'copy' || dialog?.kind === 'move') && (!dialogInput.trim() || dialogInput.trim() === dialog.full))
              || (dialog?.kind === 'mkdir' && !dialogInput.trim())
              || (dialog?.kind === 'copyToCard' && !dialogInput.trim())}
            onClick={confirmDialog}
          >
            {dialog?.kind === 'trash' ? 'Move to Trash'
              : dialog?.kind === 'rename' ? 'Rename'
                : dialog?.kind === 'copy' || dialog?.kind === 'batchCopy' ? 'Copy'
                  : dialog?.kind === 'move' || dialog?.kind === 'batchMove' ? 'Move'
                    : dialog?.kind === 'mkdir' ? 'Create folder'
                      : dialog?.kind === 'restore' ? 'Restore'
                        : dialog?.kind === 'restoreSnapshot' ? 'Restore snapshot'
                          : dialog?.kind === 'uploadOverwrite' ? 'Overwrite and upload'
                            : dialog?.kind === 'copyToCard' ? 'Copy to card'
                              : 'Delete saved server'}
          </KitButton>
        </div>
      </KitDialog>
    </section>
    </DndProvider>
  );
}
