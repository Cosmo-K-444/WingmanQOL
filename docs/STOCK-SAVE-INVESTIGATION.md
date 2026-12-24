# STOCK SAVE INVESTIGATION

- Recorded 25 Dec 2026.
- Final decision: SampQOL route, File page Save sidecar only, stock project saved through stock Project menu, sidecar hooks to stock save and load.
- No synthetic Project-menu route, no internal save call, no helper probe. Helper probe scope was prepared and rolled back, do not build, install, or run it.
- No build starts from this record alone.

## STOCK-SAVE-INVESTIGATION.txt

Stock Save Project internal route investigation
Firmware 1.4.0.8, stock binary stripped AArch64 PIE
Investigation only. No build, no device change.

Verdict
- No safe direct stock save call is proven yet.
- A plausible internal route exists: emit the stock onProjectSave signal on the live AC50FileBrowsing object, on the UI thread, with a juce::File target.
- That route is unproven until object location, signal layout, UI-thread posting, and completion are measured on a throwaway project.
- Synthetic menu keys remain the only measured route. Internal route could replace menu keys only after throwaway proof.

Proven from decompile
- ProjectSaveScreen constructor at 0x1cbdde0 takes ServiceLocator reference.
- Primary vtable at 0x76f4998. Secondary vtable at 0x76f4b10, offset -176.
- Constructor reads services from ServiceLocator: AC50ControlSurface, AC50FileBrowsing, Messages, plus one GOT-resolved service type.
- ServiceLocator lookup helper at 0x1a41320, called under a mutex, keyed by typeinfo pointer. Missing service logs "ServiceLocator::Get: service not registered".
- AC50FileBrowsing typeinfo at 0x76e8950, vtable at 0x76e8978.
- AC50FileManagement typeinfo at 0x76e8a28, vtable at 0x76e8aa8.
- AC50FileBrowsing signals: onSampleSelected, onProjectSelected, onTrackSelected, onProjectSave, onNewProject, onSamplePreview, onSampleSave, onTrackSave. onProjectSave carries juce::File.
- AC50FileBrowsingActions constructor takes AC50FileBrowsing, AC50FileManagement, AutoLoadProperties, SampleFileAudition, DiskSpaceMonitor, Questions, with lambdas for File, File plus bool, void, and File plus shared sample. This is the action side listening to browsing signals.
- SaveProjectSamples on AC5xFileManagement takes String, ProjectFileList, MpcProgressHub pointer, bool, completion callback with result map. Samples only, not whole project entry.
- ProjectSaveScreen listeners include UIThreadOnly file signal. Save screen work belongs on UI thread.
- JUCE MessageManager::callAsync exists in stock binary. UI work posting route exists in principle.
- No direct branch callers into ProjectSaveScreen constructor or save-screen region were found. Screens are reached through stored function pointers, vtables, and factory registration, not plain calls.
- Helper runs in-process as LD_PRELOAD shim inside stock process. Stock base address and internal offsets are reachable in principle.

Unproven
- Exact memory location of live ServiceLocator or AC50FileBrowsing object from helper context. No global pointer was pinned.
- Exact offset of onProjectSave signal inside AC50FileBrowsing object, and signal emit function signature and layout.
- Whether emitting onProjectSave alone saves whole project, or also needs name screen state, folder state, overwrite answer, and progress hub setup.
- Exact completion signal order: onProjectSave listener completion, progress callback, helper project close-write.
- MessageManager singleton access and callAsync function address and std::function layout from helper code.
- Object lifetime during save. Screen or browsing object could be destroyed or replaced while save runs.
- Firmware update stability. All offsets are 1.4.0.8 only.

Exact object, thread, arguments, completion
- Object: live AC50FileBrowsing instance registered in ServiceLocator. ProjectSaveScreen is the screen that collects name and emits the signal; the screen itself is not the save engine.
- Thread: UI thread only. Helper trigger thread must post work through MessageManager::callAsync or an equivalent proven UI queue.
- Arguments: juce::File target for onProjectSave. File object layout and construction route from helper are unproven.
- Completion: unproven order. Candidates are action completion callback, progress hub finish, and helper-observed project file close-write. Report stock saved only after close-write on the target project file.

Crash risk
- High if called from helper thread directly. UIThreadOnly listeners and JUCE component state assume UI thread.
- High if object pointer is found by memory scan without identity proof. False positive pointer means calling into wrong object.
- High if juce::File or std::function layout differs. Wrong layout corrupts stack or heap.
- Medium after UI-thread posting, pinned object identity, and throwaway proof. Firmware change resets proof.

Proof steps on throwaway project
1. Read-only helper probe: locate stock base, scan for AC50FileBrowsing vtable pointer 0x76e8978 offset, log candidate object addresses only. No calls.
2. Identity check: candidate count must be one stable object across screen changes, or route stops.
3. Signal layout check: compare candidate object bytes before and after opening Project menu and Save screen, read-only, to pin onProjectSave signal offset.
4. UI-thread check: post a no-op through MessageManager::callAsync from helper, log thread id inside callback versus stock UI thread id.
5. Throwaway save: emit onProjectSave with throwaway target file, watch project close-write, file contents, screen state, and crash log.
6. Repeat with existing throwaway project name to measure overwrite behaviour.
7. Only after all steps pass: consider replacing synthetic menu keys.

Method note
- Manual RTTI, vtable, relocation, string xref, and disassembly analysis on the extracted stock binary.
- Full Ghidra auto-analysis of the 123 MB binary did not finish inside the session window and was stopped. No Ghidra decompile output is claimed.

## WEBSERVER-REMOTE-SAVE-INVESTIGATION.txt

Stock webserver and remote screen save investigation
Firmware 1.4.0.8, investigation only, no device contact, no save command sent

Verdict
- No project save, file save, Project menu, load project, or autosave trigger command found in stock webserver or remote screen routes.
- Webserver route is generic file and object bridge. Remote screen route is screen frames plus input injection.
- Neither route replaces synthetic Project menu keys with a direct save command.

az0x-webserver binary
- Separate service: /usr/libexec/az0x-webserver, az0x-webserver.service.
- Config: /etc/az0x-webserver/az0x-webserver.conf. Local IPC socket: /tmp/az0x-webserver.
- HTTP routes found in strings: /api, /api/auth, /auth, /files, /files/, /legal, /software-update, /testapp, /timedate, /upload.
- /files and /upload are generic filesystem operations: list, download, upload, rename or move, delete, overwrite rules, filesystem change notifications.
- /software-update accepts update image and starts update process. /testapp accepts test application package and launch command. Neither is project save.
- /timedate sets time when endpoint enabled. /legal serves licence files.
- No strings for project, .xpj, autosave, Save Project, load project, or Project menu in webserver binary.
- Save strings found only for web auth state and uploaded file saved messages.

Webserver object bridge
- Webserver holds generic DataModel object registry over local IPC.
- Local clients can register objects, properties, methods, filesystem access.
- Web clients can call registered methods through /api route with object path, method name, arguments.
- IPC message names include addClient, addObject, addProperty, callMethod, methodReturn, addFilesystemAccess, pairing and session messages.
- Stock application strings show no addObject, callMethod, objectPath, webAccess, or /files registration strings.
- Stock application linked libraries include az0x info, splash, hardware control libraries. No webserver client library found in dynamic library list.
- Result: no evidence stock application registers a project save object or method with webserver.
- A registered method could exist under a name not visible in strings only if another local client registers it at runtime. No such client or method found in checked material.

Webserver authentication
- Pairing PIN and paired web sessions. Auth state file: az0x-webserver-auth-data.json.
- /api/auth route, session cookie HttpOnly and SameSite Strict, blocked addresses, unpaired session and pairing request switches.
- Authentication can be disabled by config. Disabled authentication gives unrestricted web access to exposed routes.
- Filesystem routes still need read or write access for target location.

Remote screen route
- Remote Screen lives inside stock application, TCP port 7447, protocol remote-screen/v1, RSCR-client and RSCR-server.
- Password property: Enhancements.RemoteScreenPassword. Sibling switches: RemoteScreen, RemoteScreenAllowControl, RemoteScreenHighRefreshRate, RemoteScreenShareAudio.
- Server code strings show framebuffer capture, tile encoding, audio sharing, viewer login, browser WebSocket viewer.
- Input route is uinput injection: touch, mouse, keyboard. No application command messages found.
- Existing WingmanQOL remote_screen code is view-only relay: login proof, frame tiles, ping, acknowledgement. No control or save messages sent.
- Remote screen control, if used for save, is still synthetic input into stock screens. Same flimsy class as synthetic menu keys, with added password, AllowControl, uinput, and screen-state dependence.

SampQOL documentation check
- No webserver, az0x object, /api, callMethod, or DataModel save route found.
- SampQOL Save Project route is its own folder and name flow, SHIFT+B3 random name in save screen.
- Firmware 1.4 Remote Screen listed as developer feature only.

Arguments and completion
- No save command, therefore no save arguments and no save completion signal in either route.
- Generic webserver method return exists for registered methods, but no stock save method registered in checked material.
- Generic filesystem upload completion exists, but uploading or copying a file does not make stock application save live project state.

Risk
- Using /files or /upload to copy project files: medium risk, can overwrite or mismatch live project and sidecar, does not save live stock state.
- Using /testapp or /software-update: high risk, unrelated execution and update routes, not save routes.
- Using remote screen input for Project menu: high break risk, same screen-state dependence as synthetic keys plus authentication and control switches.
- Depending on undocumented webserver object registration: high break risk until runtime registry is proven to contain a save method.

Proof steps on throwaway setup, only with explicit approval
1. Read-only list webserver routes and registered objects or methods from local IPC or paired web session. Log names only.
2. Confirm whether any object path or method name mentions project, save, load, autosave, file browsing, or menu action.
3. If a candidate method exists, record exact object path, method name, argument metadata, result metadata, authentication needed.
4. Test candidate only on throwaway project, with project file hash and close-write watched before and after.
5. Report stock saved only after target .xpj close-write and reload check.
6. If registry has no candidate, close webserver and remote screen save route as not available.

Conclusion
- Webserver and remote screen do not provide a proven direct stock project save command.
- Remaining routes stay: internal onProjectSave investigation, AutoSave temp project investigation, sidecar-only honest Save, or synthetic menu keys with known flimsiness.
