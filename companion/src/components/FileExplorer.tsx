import { useEffect, useMemo, useRef, useState } from 'react';
import { DndProvider } from 'react-dnd';
import { HTML5Backend } from 'react-dnd-html5-backend';
import {
  ChonkyActions, ChonkyIconName, FullFileBrowser, defineFileAction,
  type FileActionHandler, type FileData,
} from 'chonky2';
import { logControlClick, useStore } from '../store';
import {
  copyUnitFile, deleteToTrash, inspectKitOrSxq, listFiles, listInternalFiles,
  listSnapshots, listTrash, mkdirUnit, moveUnitFile, renameUnitFile,
  restoreFromTrash, restoreSnapshot, uploadFileWithProgress,
  type UnitFileEntry,
} from '../api';
import { KitButton, KitDialog } from './kit';

/** 0.3.63 File page: Chonky2 (MIT) explorer restyled to the approved mockup.
 * Card (SD) and Internal tabs only — SMB/AFP removed completely (Item 23).
 * Save writes WingmanQOL sidecar only (Item 17). Double-click .xpj shows
 * an honest Load Project warning dialog (Item 16). */

type Tab = 'card' | 'internal';

const KIT_EXTS = ['.xpm', '.xpj', '.xpn'];
const AUDIO_EXTS = ['.wav', '.mp3', '.ogg', '.flac', '.m4a', '.aif', '.aiff'];
const extOf = (name: string) => {
  const i = name.lastIndexOf('.');
  return i >= 0 ? name.slice(i).toLowerCase() : '';
};
const joinPath = (dir: string, name: string) => (dir ? `${dir}/${name}` : name);

const ROOT_ID = '__wingman_root__';
const fromChonkyId = (id: string) => (id === ROOT_ID ? '' : id);

function touchesAutorun(p: string): boolean {
  const segs = p.split('/').filter(Boolean).map((s) => s.toLowerCase());
  return segs.includes('autorun') || segs.includes('autorun.sh');
}

function isProtectedSystemFolder(name: string, parentPath: string): boolean {
  const low = name.toLowerCase();
  if (low === 'trash' || low === '.trash') return true;
  if (!parentPath && (low === 'wingmanqol' || low === 'settings' || low === 'system' || low === 'system volume information')) return true;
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
  | { kind: 'loadProject'; full: string; name: string }
  | { kind: 'autorunWarn'; next: () => void }
  | null;

export function FileExplorerPanel() {
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);

  const [tab, setTab] = useState<Tab>('card');
  const [path, setPath] = useState('');
  const [entries, setEntries] = useState<UnitFileEntry[]>([]);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState('');
  const [selectedIds, setSelectedIds] = useState<string[]>([]);
  const setFileInspector = useStore((s) => s.setFileInspector);
  const [trash, setTrash] = useState<Record<string, unknown>[]>([]);
  const [snapshots, setSnapshots] = useState<Record<string, unknown>[]>([]);
  const [dialog, setDialog] = useState<FileDialog>(null);
  const [dialogInput, setDialogInput] = useState('');
  const [dialogOverwrite, setDialogOverwrite] = useState(false);
  const [inspectResult, setInspectResult] = useState<Record<string, unknown> | null>(null);
  const [dropActive, setDropActive] = useState(false);

  const [uploads, setUploads] = useState<UploadItem[]>([]);
  const uploadPending = useRef<{ id: number; file: File; destDir: string; root: Tab }[]>([]);
  const uploadAbort = useRef(new Map<number, () => void>());
  const pathRef = useRef('');
  const uploadSeq = useRef(0);
  const uploadRunning = useRef(false);
  const fileInputRef = useRef<HTMLInputElement>(null);
  const refreshSeq = useRef(0);

  const openDialog = (d: FileDialog, input = '') => {
    setDialogInput(input); setDialogOverwrite(false); setDialog(d);
  };

  const refresh = async (p: string, opts?: { tab?: Tab }) => {
    const which = opts?.tab ?? tab;
    const seq = ++refreshSeq.current;
    pathRef.current = p;
    setPath(p); setError(''); setSelectedIds([]);
    setLoading(true);
    try {
      const list = which === 'card' ? await listFiles(unitUrl, p) : await listInternalFiles(unitUrl, p);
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

  useEffect(() => {
    setInspectResult(null);
    void refresh('', { tab });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [unitUrl, tab]);

  const shown = useMemo(() => entries.filter((e) =>
    !e.name.startsWith('.') && e.name !== 'System' && e.name !== 'System Volume Information'),
  [entries]);

  const files: FileData[] = useMemo(() => shown.map((e) => {
    const protectedDir = e.directory && isProtectedSystemFolder(e.name, path);
    return {
      id: joinPath(path, e.name),
      name: e.name,
      isDir: e.directory,
      size: e.directory ? undefined : e.size,
      modDate: e.modified ? new Date(e.modified * 1000) : undefined,
      renamable: !protectedDir,
      draggable: !protectedDir,
      droppable: e.directory && !protectedDir,
      wingmanProtected: protectedDir,
    };
  }), [shown, path]);

  const rootLabel = tab === 'card' ? 'SD Card' : 'Internal';
  const folderChain: FileData[] = useMemo(() => {
    const chain: FileData[] = [{ id: ROOT_ID, name: rootLabel, isDir: true, droppable: true }];
    let acc = '';
    for (const part of path.split('/').filter(Boolean)) {
      acc = joinPath(acc, part);
      chain.push({ id: acc, name: part, isDir: true, droppable: true });
    }
    return chain;
  }, [path, rootLabel]);

  const selectedEntries = selectedIds
    .map((id) => entries.find((e) => joinPath(path, e.name) === id))
    .filter((e): e is UnitFileEntry => Boolean(e));
  const preview = selectedEntries[0];
  const previewFull = preview ? joinPath(path, preview.name) : '';
  const previewProtected = Boolean(preview && preview.directory && isProtectedSystemFolder(preview.name, path));

  const downloadUrlFor = (full: string) => {
    const base = unitUrl.replace(/\/+$/, '');
    return tab === 'internal'
      ? `${base}/api/files/internal/download?path=${encodeURIComponent(full)}`
      : `${base}/api/files/download?path=${encodeURIComponent(full)}`;
  };
  const triggerDownload = (full: string) => {
    const a = document.createElement('a');
    a.href = downloadUrlFor(full); a.download = '';
    document.body.appendChild(a); a.click(); a.remove();
  };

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
      uploadPending.current.push({ id, file, destDir, root: tab });
      return { id, name: file.name, size: file.size, sent: 0, status: 'queued' as const };
    });
    setUploads((prev) => [...prev.filter((i) => i.status === 'queued' || i.status === 'uploading'), ...items]);
    void runUploadQueue();
  };

  const guardAutorun = (paths: string[], next: () => void) => {
    if (paths.some((p) => touchesAutorun(p))) {
      openDialog({ kind: 'autorunWarn', next });
      return;
    }
    next();
  };

  const cancelUpload = (id: number) => {
    const abort = uploadAbort.current.get(id);
    if (abort) abort();
    else {
      uploadPending.current = uploadPending.current.filter((j) => j.id !== id);
      setUploads((items) => items.map((i) => i.id === id ? { ...i, status: 'cancelled' } : i));
    }
  };

  useEffect(() => {
    setFileInspector({
      uploads,
      trash,
      snapshots,
      onCancelUpload: cancelUpload,
      onClearFinishedUploads: () => setUploads((items) => items.filter((i) => i.status === 'queued' || i.status === 'uploading')),
      onRestoreTrash: (id, originalPath) => openDialog({ kind: 'restore', id, originalPath }),
      onRestoreSnapshot: (name) => openDialog({ kind: 'restoreSnapshot', name }),
    });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [uploads, trash, snapshots]);

  const startUpload = async (list: File[], destDir: string) => {
    if (list.length === 0) return;
    const cleanDest = fromChonkyId(destDir);
    let existing: string[] = [];
    try {
      const listing = cleanDest === path ? entries
        : tab === 'card' ? await listFiles(unitUrl, cleanDest) : await listInternalFiles(unitUrl, cleanDest);
      existing = listing.map((e) => e.name);
    } catch { existing = []; }
    const conflicts = list.map((f) => f.name).filter((n) => existing.includes(n));
    const proceed = () => {
      if (conflicts.length > 0) openDialog({ kind: 'uploadOverwrite', files: list, destDir: cleanDest, conflicts });
      else queueUploads(list, cleanDest);
    };
    guardAutorun([cleanDest, ...list.map((f) => joinPath(cleanDest, f.name))], proceed);
  };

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
    void inspectKitOrSxq(unitUrl, tab, full).then(setInspectResult)
      .catch((e) => setError(e instanceof Error ? e.message : 'inspect failed'));
  };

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
        const tid = fromChonkyId(target.id);
        if (target.isDir) {
          void refresh(tid);
        } else {
          setSelectedIds([tid]);
          // Item 16: double-click .xpj shows warning dialog (Load Project / Cancel).
          if (extOf(target.name) === '.xpj') {
            openDialog({ kind: 'loadProject', full: tid, name: target.name });
          }
        }
        return;
      }
      case ChonkyActions.ChangeSelection.id:
        setSelectedIds([...(payload.selection as Set<string>)].map(fromChonkyId).filter(Boolean));
        return;
      case ChonkyActions.MoveFiles.id: {
        const destDir = fromChonkyId((payload.destination as FileData).id);
        const items = (payload.files as FileData[]).map((f) => ({ full: fromChonkyId(f.id), name: f.name }));
        if (items.some((i) => joinPath(destDir, i.name) === i.full)) return;
        openDialog({ kind: 'batchMove', items, destDir });
        return;
      }
      case ChonkyActions.CopyFilesTo.id: {
        const destDir = fromChonkyId((payload.destination as FileData).id);
        const items = (payload.files as FileData[]).map((f) => ({ full: fromChonkyId(f.id), name: f.name }));
        openDialog({ kind: 'batchCopy', items, destDir });
        return;
      }
      case ChonkyActions.DropFiles.id:
        void startUpload(payload.files as File[], fromChonkyId((payload.destination as FileData).id));
        return;
      case ChonkyActions.UploadFiles.id:
        fileInputRef.current?.click();
        return;
      case ChonkyActions.CreateFolder.id:
        openDialog({ kind: 'mkdir' }, 'New Folder');
        return;
      case ChonkyActions.DownloadFiles.id:
        selected.filter((f) => !f.isDir).forEach((f) => triggerDownload(f.id));
        if (selected.some((f) => f.isDir)) setError('Folders cannot be downloaded; select individual files.');
        return;
      case ChonkyActions.DeleteFiles.id:
        trashItems(selected.map((f) => ({ full: f.id, name: f.name, isDir: Boolean(f.isDir) })));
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
      default:
        return;
    }
  }) as FileActionHandler;

  const fileActions = [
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
      case 'autorunWarn':
        d.next();
        return;
      case 'loadProject':
        logControlClick('file-load-project', 'sampqol');
        void command({ type: 'load_project', path: d.full }, (s) => s).then((res) => {
          const r = (res ?? {}) as Record<string, unknown>;
          if (r.ok === false) {
            setError(typeof r.error === 'string' ? r.error : 'Load Project failed.');
          } else {
            note(`Bound Companion & sidecar to "${d.name}". Stock MPC Sample must still open the project directly (no internal stock load call proven).`);
          }
        });
        return;
      case 'trash':
        logControlClick('file-trash', 'dfos');
        guardAutorun(d.items.map((i) => i.full), () => {
          void runBatch('Move to Trash', d.items.map((i) => () => deleteToTrash(unitUrl, tab, i.full)));
        });
        return;
      case 'rename': {
        const next = dialogInput.trim();
        if (!next || next === d.name) return;
        const parent = d.full.includes('/') ? d.full.slice(0, d.full.lastIndexOf('/')) : '';
        logControlClick('file-rename', 'dfos');
        guardAutorun([d.full, joinPath(parent, next)], () => {
          void renameUnitFile(unitUrl, tab, d.full, next).then(() => void refresh(path))
            .catch((e) => setError(e instanceof Error ? e.message : 'rename failed'));
        });
        return;
      }
      case 'copy':
      case 'move': {
        const dst = dialogInput.trim();
        if (!dst || dst === d.full) return;
        logControlClick(d.kind === 'copy' ? 'file-copy' : 'file-move', 'dfos');
        guardAutorun([d.full, dst], () => {
          const op = d.kind === 'copy'
            ? copyUnitFile(unitUrl, tab, d.full, dst, dialogOverwrite)
            : moveUnitFile(unitUrl, tab, d.full, dst, dialogOverwrite);
          void op.then(() => void refresh(path))
            .catch((e) => setError(e instanceof Error ? e.message : `${d.kind} failed`));
        });
        return;
      }
      case 'batchCopy':
      case 'batchMove': {
        const move = d.kind === 'batchMove';
        logControlClick(move ? 'file-drag-move' : 'file-paste-copy', 'dfos');
        guardAutorun([...d.items.map((i) => i.full), ...d.items.map((i) => joinPath(d.destDir, i.name))], () => {
          void runBatch(move ? 'Move' : 'Copy', d.items.map((i) => () => move
            ? moveUnitFile(unitUrl, tab, i.full, joinPath(d.destDir, i.name), dialogOverwrite)
            : copyUnitFile(unitUrl, tab, i.full, joinPath(d.destDir, i.name), dialogOverwrite)));
        });
        return;
      }
      case 'mkdir': {
        const name = dialogInput.trim();
        if (!name) return;
        logControlClick('file-mkdir', 'dfos');
        void mkdirUnit(unitUrl, tab, joinPath(path, name)).then(() => void refresh(path))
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
                        : dialog.kind === 'loadProject' ? `Load Project "${dialog.name}"?`
                          : dialog.kind === 'autorunWarn' ? 'Modifying autorun can break WingmanQOL boot. Continue?'
                            : '';

  return (
    <DndProvider backend={HTML5Backend}>
    <section className="panel file-explorer" aria-label="File">
      <div className="panel-head"><h2>File</h2></div>

      <div className="file-explorer-tabs">
        {(['card', 'internal'] as Tab[]).map((t) => (
          <button
            key={t}
            type="button"
            className={`file-tab-btn${tab === t ? ' active' : ''}`}
            onClick={() => setTab(t)}
          >
            {t === 'card' ? 'SD Card' : 'Internal'}
          </button>
        ))}
        <button type="button" className="file-action-btn-blue" onClick={() => fileInputRef.current?.click()}>
          Upload…
        </button>
        <button
          type="button"
          className="file-action-btn-orange"
          title="Saves WingmanQOL sidecar data only. Save the stock project from the MPC Sample."
          onClick={() => {
            logControlClick('file-save-sidecar', 'sampqol');
            void command({ type: 'save_project' }, (s) => s).then((res) => {
              const r = (res ?? {}) as Record<string, unknown>;
              if (r.ok === false) {
                setError(typeof r.error === 'string' ? r.error : 'Sidecar save failed.');
              } else {
                note('Sidecar saved only — stock MPC Sample project was not saved.');
              }
            });
          }}
        >
          Save Sidecar
        </button>
        <input ref={fileInputRef} type="file" multiple hidden aria-label="Upload files"
          onChange={(e) => {
            const list = e.target.files ? [...e.target.files] : [];
            e.target.value = '';
            void startUpload(list, path);
          }} />
      </div>

      {error && <p className="muted file-explorer-error" role="alert">{error}</p>}

      <div
        className={`file-explorer-dropzone${dropActive ? ' active' : ''}`}
        onDragOver={(e) => { e.preventDefault(); setDropActive(true); }}
        onDragLeave={() => setDropActive(false)}
        onDrop={(e) => {
          e.preventDefault(); setDropActive(false);
          void startUpload([...e.dataTransfer.files], path);
        }}
      >
        Drop files here to upload to {rootLabel}{path ? `/${path}` : ''}
      </div>

      <div className="file-explorer-main">
        <div className="file-explorer-browser">
          <FullFileBrowser
            key={tab}
            files={files}
            folderChain={folderChain}
            fileActions={fileActions}
            onFileAction={handleFileAction}
            darkMode
            loading={loading}
            disableDragAndDrop={false}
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
                {!previewProtected && (
                  <>
                    <button type="button" className="file-action-btn-blue" onClick={() =>
                      openDialog({ kind: 'rename', full: previewFull, name: preview.name, isDir: preview.directory },
                        preview.name)}>Rename…</button>
                    <button type="button" className="file-action-btn-blue" onClick={() =>
                      openDialog({ kind: 'copy', full: previewFull, name: preview.name }, `${previewFull}.copy`)}>Copy…</button>
                    <button type="button" className="file-action-btn-blue" onClick={() =>
                      openDialog({ kind: 'move', full: previewFull, name: preview.name }, previewFull)}>Move…</button>
                    <button type="button" className="file-tab-btn active" onClick={() =>
                      trashItems(selectedEntries.map((e) => ({
                        full: joinPath(path, e.name), name: e.name, isDir: e.directory,
                      })))}>Trash{selectedEntries.length > 1 ? ` (${selectedEntries.length})` : ''}</button>
                  </>
                )}
                {previewProtected && <p className="muted">Protected system folder: cannot rename, move, copy or trash.</p>}
                {!preview.directory && KIT_EXTS.includes(extOf(preview.name)) && (
                  <button type="button" className="file-action-btn-orange" onClick={() => inspectKit(previewFull)}>Inspect Kit</button>
                )}
              </div>
              {inspectResult && (
                <pre className="file-explorer-inspect">{JSON.stringify(inspectResult, null, 1).slice(0, 4000)}</pre>
              )}
            </>
          ) : (
            <p className="muted" style={{ color: '#4b473f', margin: 0 }}>
              Select a file to inspect, download, rename, move, copy, or trash.
            </p>
          )}
        </aside>
      </div>

      <KitDialog open={Boolean(dialog)} title={dialogTitle} onClose={() => setDialog(null)}>
        {dialog?.kind === 'loadProject' && (
          <p className="muted">
            Double-clicked <code>{dialog.full}</code>. This binds Companion and its sidecar to that project file.
            No direct internal stock load call is proven on firmware 1.4.0.8, so open the project on the MPC Sample itself too.
          </p>
        )}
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
        {(dialog?.kind === 'rename' || dialog?.kind === 'copy' || dialog?.kind === 'move' || dialog?.kind === 'mkdir') && (
          <input type="text" autoFocus value={dialogInput}
            onChange={(e) => setDialogInput(e.target.value)}
            style={{ width: '100%', marginTop: 8 }} />
        )}
        {(dialog?.kind === 'copy' || dialog?.kind === 'move' || dialog?.kind === 'batchCopy'
          || dialog?.kind === 'batchMove' || dialog?.kind === 'restore') && (
          <label className="inline" style={{ marginTop: 8 }}>
            <input type="checkbox" checked={dialogOverwrite}
              onChange={(e) => setDialogOverwrite(e.target.checked)} />
            Overwrite if destination exists
          </label>
        )}
        <div className="row" style={{ justifyContent: 'flex-end', gap: 8, marginTop: 12 }}>
          <KitButton variant="normal" onClick={() => setDialog(null)}>Cancel</KitButton>
          <KitButton
            variant={dialog?.kind === 'trash' || dialog?.kind === 'autorunWarn' ? 'danger' : 'primary'}
            disabled={(dialog?.kind === 'rename' && (!dialogInput.trim() || dialogInput.trim() === dialog.name))
              || ((dialog?.kind === 'copy' || dialog?.kind === 'move') && (!dialogInput.trim() || dialogInput.trim() === dialog.full))
              || (dialog?.kind === 'mkdir' && !dialogInput.trim())}
            onClick={confirmDialog}
          >
            {dialog?.kind === 'autorunWarn' ? 'Continue'
              : dialog?.kind === 'loadProject' ? 'Load Project'
              : dialog?.kind === 'trash' ? 'Move to Trash'
              : dialog?.kind === 'rename' ? 'Rename'
                : dialog?.kind === 'copy' || dialog?.kind === 'batchCopy' ? 'Copy'
                  : dialog?.kind === 'move' || dialog?.kind === 'batchMove' ? 'Move'
                    : dialog?.kind === 'mkdir' ? 'Create folder'
                      : dialog?.kind === 'restore' ? 'Restore'
                        : dialog?.kind === 'restoreSnapshot' ? 'Restore snapshot'
                          : 'Overwrite and upload'}
          </KitButton>
        </div>
      </KitDialog>
    </section>
    </DndProvider>
  );
}
