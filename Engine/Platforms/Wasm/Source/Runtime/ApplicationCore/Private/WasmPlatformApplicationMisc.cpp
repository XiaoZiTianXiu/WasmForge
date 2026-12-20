// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmPlatformApplicationMisc.h"
#include "Null/NullApplication.h"
#include "WasmApplication.h"
#include "Containers/StringConv.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformMisc.h"
#include "Logging/LogMacros.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Templates/SharedPointer.h"
#include <atomic>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

DEFINE_LOG_CATEGORY_STATIC(LogWasmFileDialog, Log, All);

static FWasmApplication* GWasmApplication = nullptr;

/** The canvas size in device pixels (index.html sizes it from its CSS size), packed as width | height << 16; 0 without a canvas */
EM_JS(int, WasmPlatformApplicationMisc_CanvasSize, (), {
	var Canvas = (typeof Module !== "undefined" && Module["canvas"]) ? Module["canvas"] : null;
	return Canvas ? ((Canvas.width & 0xFFFF) | ((Canvas.height & 0xFFFF) << 16)) : 0;
});

/** Main thread: returns 1 when running inside an interactive browser DOM environment. */
EM_JS(int, WasmFileDialog_HasDom, (), {
	return (typeof document !== "undefined" && !!document.body) ? 1 : 0;
});

/**
 * Main thread: ensures the browser File System Access API & progressive fallback state object exists on Module.
 * Supports:
 * - showOpenFilePicker / showSaveFilePicker / showDirectoryPicker with IDesktopPlatform filter parsing
 * - Pointer lock release (marking Module["ueWebExitingLock"] = true so Escape is not synthesized)
 * - Transient user activation top-layer <dialog> prompt fallback
 * - <input type="file"> (including webkitdirectory) and Blob <a download> progressive fallbacks
 * - Streaming chunk reads/writes over HandleId stored in Module["WasmPickedFiles"]
 */
EM_JS(void, WasmFileDialog_RunOnMainThread, (int Mode, double TitlePtr, double DefaultFilePtr, double DefaultPathPtr,
	double FileTypesPtr, int Flags, double OutPayloadPtrAddr, double OutReadyAddr, double OutPendingCounterAddr), {
	var getI32 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAP32.buffer) ? new Int32Array(wasmMemory.buffer) : HEAP32;
	};
	var getF64 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAPF64.buffer) ? new Float64Array(wasmMemory.buffer) : HEAPF64;
	};
	var writeDone = function(Serialized) {
		var F64 = getF64();
		var I32 = getI32();
		F64[Number(OutPayloadPtrAddr) / 8] = Number(stringToNewUTF8(Serialized));
		var ReadyIdx = Number(OutReadyAddr) / 4;
		Atomics.store(I32, ReadyIdx, 1);
		if (typeof Atomics.notify === "function") {
			try { Atomics.notify(I32, ReadyIdx, 1); } catch (_) {}
		}
		if (Number(OutPendingCounterAddr) !== 0) {
			var PendingIdx = Number(OutPendingCounterAddr) / 4;
			Atomics.store(I32, PendingIdx, 1);
			if (typeof Atomics.notify === "function") {
				try { Atomics.notify(I32, PendingIdx, 1); } catch (_) {}
			}
		}
	};

	if (typeof Module === "undefined" || typeof document === "undefined" || !document.body) {
		writeDone("0\t0\t0\t\tBrowser%20DOM%20unavailable");
		return;
	}

	var State = Module["ueWasmFileDialogs"];
	if (!State) {
		State = Module["ueWasmFileDialogs"] = ({
			"dialogTail": Promise.resolve(),
			"pickedFiles": new Map(),
			"nextPickedId": 1
		});
		globalThis["WasmPickedFiles"] = State["pickedFiles"];
		Module["WasmPickedFiles"] = State["pickedFiles"];

		State["parseFileFilters"] = function(FileTypes) {
			var Raw = String(FileTypes || "").trim();
			var Types = [];
			var AllExts = [];
			var HasWildcard = false;
			if (!Raw) {
				return ({ "types": Types, "acceptAttr": "", "excludeAcceptAllOption": false });
			}
			var Parts = Raw.split("|");
			var Pairs = [];
			if (Parts.length === 1) {
				Pairs.push(["Files", Parts[0]]);
			} else {
				for (var i = 0; i + 1 < Parts.length; i += 2) {
					Pairs.push([Parts[i], Parts[i + 1]]);
				}
				if (Parts.length % 2 === 1 && Parts[Parts.length - 1].trim()) {
					Pairs.push(["Files", Parts[Parts.length - 1]]);
				}
			}
			var ExtPattern = new RegExp("^[.][a-z0-9][a-z0-9._+-]{0,14}$");
			for (var p = 0; p < Pairs.length; ++p) {
				var Desc = String(Pairs[p][0] || "Files").trim() || "Files";
				var ExtSpec = String(Pairs[p][1] || "").trim();
				var Exts = [];
				var Tokens = ExtSpec.split(";");
				for (var j = 0; j < Tokens.length; ++j) {
					var Tok = Tokens[j].trim();
					if (!Tok) { continue; }
					if (Tok === "*" || Tok === "*.*") {
						HasWildcard = true;
						continue;
					}
					if (Tok.startsWith("*")) { Tok = Tok.slice(1); }
					if (!Tok.startsWith(".")) { Tok = "." + Tok; }
					Tok = Tok.toLowerCase();
					if (ExtPattern.test(Tok)) {
						if (!Exts.includes(Tok)) { Exts.push(Tok); }
						if (!AllExts.includes(Tok)) { AllExts.push(Tok); }
					}
				}
				if (Exts.length > 0) {
					var AcceptMap = ({});
					AcceptMap["application/octet-stream"] = Exts;
					Types.push(({ "description": Desc, "accept": AcceptMap }));
				}
			}
			return ({
				"types": Types,
				"acceptAttr": AllExts.join(","),
				"excludeAcceptAllOption": !HasWildcard && Types.length > 0
			});
		};

		State["resolveStartIn"] = function(DefaultPath) {
			var Raw = String(DefaultPath || "").trim().toLowerCase();
			if (!Raw) { return undefined; }
			var WellKnown = ["desktop", "documents", "downloads", "music", "pictures", "videos"];
			if (WellKnown.includes(Raw)) { return Raw; }
			for (var i = 0; i < WellKnown.length; ++i) {
				if (Raw.endsWith("/" + WellKnown[i]) || Raw.endsWith(String.fromCharCode(92) + WellKnown[i])) {
					return WellKnown[i];
				}
			}
			return undefined;
		};

		State["registerPickedEntry"] = function(Entry) {
			var Id = State["nextPickedId"]++;
			Entry["id"] = Id;
			State["pickedFiles"].set(Id, Entry);
			return Id;
		};

		State["serializeResult"] = function(Res) {
			var Ok = (Res && Res["success"]) ? 1 : 0;
			var Cancelled = (Res && Res["cancelled"]) ? 1 : 0;
			var DirId = (Res && Res["directoryHandleId"]) | 0;
			var DirName = encodeURIComponent(String((Res && Res["directoryName"]) || ""));
			var ErrMsg = encodeURIComponent(String((Res && Res["error"]) || ""));
			var Lines = [Ok + "\t" + Cancelled + "\t" + DirId + "\t" + DirName + "\t" + ErrMsg];
			var Files = (Res && Array.isArray(Res["files"])) ? Res["files"] : [];
			for (var i = 0; i < Files.length; ++i) {
				var F = Files[i];
				Lines.push(
					(F["handleId"] | 0) + "\t" +
					String(Number(F["size"]) || 0) + "\t" +
					(F["writable"] ? 1 : 0) + "\t" +
					(F["downloadFallback"] ? 1 : 0) + "\t" +
					encodeURIComponent(String(F["name"] || "")) + "\t" +
					encodeURIComponent(String(F["relativePath"] || F["name"] || ""))
				);
			}
			return Lines.join("\n");
		};

		State["restoreFocus"] = function(PreviousFocus) {
			try {
				if (PreviousFocus && PreviousFocus !== document.body && PreviousFocus.isConnected && typeof PreviousFocus.focus === "function") {
					PreviousFocus.focus(({ "preventScroll": true }));
					return;
				}
				var Canvas = (typeof Module !== "undefined" && Module["canvas"]) || document.getElementById("canvas");
				if (Canvas && Canvas.isConnected && typeof Canvas.focus === "function") {
					Canvas.focus(({ "preventScroll": true }));
				}
			} catch (_) {}
		};

		State["runFileDialog"] = function(ModeName, Opts, OnDone) {
			State["dialogTail"] = State["dialogTail"].then(function() {
				return new Promise(function(Resolve) {
					var Finished = false;
					var Dialog = null;
					var ActiveInput = null;
					var FocusCleanup = null;
					var PreviousFocus = document.activeElement;

					var CleanupDom = function() {
						if (FocusCleanup) { FocusCleanup(); FocusCleanup = null; }
						if (ActiveInput && ActiveInput.parentNode) {
							try { ActiveInput.parentNode.removeChild(ActiveInput); } catch (_) {}
						}
						ActiveInput = null;
						if (Dialog) {
							try { if (Dialog.open) { Dialog.close(); } } catch (_) {}
							try { Dialog.remove(); } catch (_) {}
							Dialog = null;
						}
					};

					var Finish = function(Res) {
						if (Finished) { return; }
						Finished = true;
						CleanupDom();
						State["restoreFocus"](PreviousFocus);
						try { OnDone(Res); } catch (_) {}
						Resolve();
					};

					var Cancel = function() {
						Finish(({ "success": false, "cancelled": true, "files": [], "directoryHandleId": 0, "directoryName": "", "error": "" }));
					};

					if (!document.body) {
						Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": "Document body unavailable" }));
						return;
					}

					// Release pointer lock before opening a browser picker without triggering a synthetic Escape press.
					if (document.pointerLockElement) {
						try {
							Module["ueWebExitingLock"] = true;
							document.exitPointerLock();
						} catch (_) {}
					}

					var FilterInfo = State["parseFileFilters"](Opts["fileTypes"]);
					var StartIn = State["resolveStartIn"](Opts["defaultPath"]);
					var HasFsaOpen = typeof window.showOpenFilePicker === "function";
					var HasFsaSave = typeof window.showSaveFilePicker === "function";
					var HasFsaDir = typeof window.showDirectoryPicker === "function";
					var UseFsa = (ModeName === "open" && HasFsaOpen) || (ModeName === "save" && HasFsaSave) || (ModeName === "directory" && HasFsaDir);

					// Progressive save fallback (Firefox/Safari/non-HTTPS): allocate a Blob-backed handle and trigger <a download> on ClosePickedFile.
					if (ModeName === "save" && !UseFsa) {
						var Suggested = String(Opts["defaultFile"] || "").trim() || "download.bin";
						var HandleId = State["registerPickedEntry"](({
							"kind": "writable",
							"handle": null,
							"file": null,
							"writable": null,
							"seqChunks": [],
							"writes": [],
							"name": Suggested,
							"relativePath": Suggested,
							"size": 0,
							"writableFlag": true,
							"downloadFallback": true
						}));
						Finish(({
							"success": true,
							"cancelled": false,
							"files": [({ "handleId": HandleId, "size": 0, "writable": true, "downloadFallback": true, "name": Suggested, "relativePath": Suggested })],
							"directoryHandleId": 0,
							"directoryName": "",
							"error": ""
						}));
						return;
					}

					var CollectFsaDir = async function(DirHandle, Prefix, OutFiles, Limit) {
						if (!DirHandle || typeof DirHandle.entries !== "function" || OutFiles.length >= Limit) { return; }
						for await (var Pair of DirHandle.entries()) {
							if (OutFiles.length >= Limit) { break; }
							var EntryName = Pair[0];
							var EntryHandle = Pair[1];
							var Rel = Prefix ? (Prefix + "/" + EntryName) : EntryName;
							if (EntryHandle && EntryHandle.kind === "file") {
								var FileObj = await EntryHandle.getFile();
								var Hid = State["registerPickedEntry"](({
									"kind": "file",
									"handle": EntryHandle,
									"file": FileObj,
									"writable": null,
									"seqChunks": null,
									"writes": null,
									"name": FileObj.name || EntryName,
									"relativePath": Rel,
									"size": Number(FileObj.size) || 0,
									"writableFlag": false,
									"downloadFallback": false
								}));
								OutFiles.push(({ "handleId": Hid, "size": Number(FileObj.size) || 0, "writable": false, "downloadFallback": false, "name": FileObj.name || EntryName, "relativePath": Rel }));
							} else if (EntryHandle && EntryHandle.kind === "directory") {
								await CollectFsaDir(EntryHandle, Rel, OutFiles, Limit);
							}
						}
					};

					var HandlePickerPromise = async function(RawPromise) {
						var Picked = await RawPromise;
						if (ModeName === "open") {
							var List = Array.isArray(Picked) ? Picked : Array.from(Picked || []);
							if (List.length === 0) { Cancel(); return; }
							var Files = [];
							for (var i = 0; i < List.length; ++i) {
								var Item = List[i];
								var IsHandle = Item && typeof Item.getFile === "function";
								var FileObj = IsHandle ? await Item.getFile() : Item;
								if (!FileObj) { continue; }
								var Name = String(FileObj.name || (Item && Item.name) || ("file_" + i));
								var Hid = State["registerPickedEntry"](({
									"kind": "file",
									"handle": IsHandle ? Item : null,
									"file": FileObj,
									"writable": null,
									"seqChunks": null,
									"writes": null,
									"name": Name,
									"relativePath": Name,
									"size": Number(FileObj.size) || 0,
									"writableFlag": false,
									"downloadFallback": false
								}));
								Files.push(({ "handleId": Hid, "size": Number(FileObj.size) || 0, "writable": false, "downloadFallback": false, "name": Name, "relativePath": Name }));
							}
							if (Files.length === 0) { Cancel(); return; }
							Finish(({ "success": true, "cancelled": false, "files": Files, "directoryHandleId": 0, "directoryName": "", "error": "" }));
						} else if (ModeName === "save") {
							var FileHandle = Picked;
							if (!FileHandle) { Cancel(); return; }
							var Writable = await FileHandle.createWritable();
							var SaveName = String(FileHandle.name || Opts["defaultFile"] || "output.bin");
							var SaveId = State["registerPickedEntry"](({
								"kind": "writable",
								"handle": FileHandle,
								"file": null,
								"writable": Writable,
								"seqChunks": null,
								"writes": null,
								"name": SaveName,
								"relativePath": SaveName,
								"size": 0,
								"writableFlag": true,
								"downloadFallback": false
							}));
							Finish(({
								"success": true,
								"cancelled": false,
								"files": [({ "handleId": SaveId, "size": 0, "writable": true, "downloadFallback": false, "name": SaveName, "relativePath": SaveName })],
								"directoryHandleId": 0,
								"directoryName": "",
								"error": ""
							}));
						} else if (ModeName === "directory") {
							if (Picked && !Array.isArray(Picked) && Picked.kind === "directory" && typeof Picked.entries === "function") {
								var DirHandle = Picked;
								var DirName = String(DirHandle.name || "folder");
								var DirId = State["registerPickedEntry"](({
									"kind": "directory",
									"handle": DirHandle,
									"file": null,
									"writable": null,
									"seqChunks": null,
									"writes": null,
									"name": DirName,
									"relativePath": DirName,
									"size": 0,
									"writableFlag": !!Opts["readWrite"],
									"downloadFallback": false
								}));
								var DirFiles = [];
								await CollectFsaDir(DirHandle, "", DirFiles, 4096);
								Finish(({ "success": true, "cancelled": false, "files": DirFiles, "directoryHandleId": DirId, "directoryName": DirName, "error": "" }));
							} else {
								var FallbackList = Array.from(Picked || []);
								if (FallbackList.length === 0) { Cancel(); return; }
								var FirstRel = String((FallbackList[0] && (FallbackList[0].webkitRelativePath || FallbackList[0].name)) || "folder");
								var FallbackDir = FirstRel.includes("/") ? FirstRel.split("/")[0] : FirstRel;
								var FallbackFiles = [];
								for (var k = 0; k < FallbackList.length && k < 4096; ++k) {
									var FObj = FallbackList[k];
									if (!FObj) { continue; }
									var FName = String(FObj.name || ("file_" + k));
									var FRel = String(FObj.webkitRelativePath || FName);
									var FHid = State["registerPickedEntry"](({
										"kind": "file",
										"handle": null,
										"file": FObj,
										"writable": null,
										"seqChunks": null,
										"writes": null,
										"name": FName,
										"relativePath": FRel,
										"size": Number(FObj.size) || 0,
										"writableFlag": false,
										"downloadFallback": false
									}));
									FallbackFiles.push(({ "handleId": FHid, "size": Number(FObj.size) || 0, "writable": false, "downloadFallback": false, "name": FName, "relativePath": FRel }));
								}
								Finish(({ "success": true, "cancelled": false, "files": FallbackFiles, "directoryHandleId": 0, "directoryName": FallbackDir, "error": "" }));
							}
						}
					};

					// Must invoke picker synchronously inside click / user activation before any await.
					var InvokePickerSync = function() {
						if (UseFsa) {
							if (ModeName === "open") {
								var PickerOpts = ({ "multiple": !!Opts["multiple"] });
								if (FilterInfo["types"].length > 0) {
									PickerOpts["types"] = FilterInfo["types"];
									PickerOpts["excludeAcceptAllOption"] = !!FilterInfo["excludeAcceptAllOption"];
								}
								if (StartIn) { PickerOpts["startIn"] = StartIn; }
								return window.showOpenFilePicker(PickerOpts);
							}
							if (ModeName === "save") {
								var SaveOpts = ({});
								var SuggestedSave = String(Opts["defaultFile"] || "").trim();
								if (SuggestedSave) { SaveOpts["suggestedName"] = SuggestedSave; }
								if (FilterInfo["types"].length > 0) {
									SaveOpts["types"] = FilterInfo["types"];
									SaveOpts["excludeAcceptAllOption"] = !!FilterInfo["excludeAcceptAllOption"];
								}
								if (StartIn) { SaveOpts["startIn"] = StartIn; }
								return window.showSaveFilePicker(SaveOpts);
							}
							var DirOpts = ({ "mode": Opts["readWrite"] ? "readwrite" : "read" });
							if (StartIn) { DirOpts["startIn"] = StartIn; }
							return window.showDirectoryPicker(DirOpts);
						}

						// Progressive fallback: hidden <input type="file"> (with multiple / webkitdirectory).
						return new Promise(function(ResInput, RejInput) {
							var SettledInput = false;
							var FocusTimer = 0;
							var Input = document.createElement("input");
							ActiveInput = Input;
							Input.type = "file";
							Input.style.cssText = "position:fixed;left:-9999px;top:0;width:1px;height:1px;opacity:0;pointer-events:none;";
							if (ModeName === "directory") {
								Input.multiple = true;
								Input.webkitdirectory = true;
								Input.setAttribute("webkitdirectory", "");
								Input.setAttribute("directory", "");
							} else {
								if (Opts["multiple"]) { Input.multiple = true; }
								if (FilterInfo["acceptAttr"]) { Input.accept = FilterInfo["acceptAttr"]; }
							}
							var DoneInput = function(Ok, Val) {
								if (SettledInput) { return; }
								SettledInput = true;
								clearTimeout(FocusTimer);
								if (FocusCleanup) { FocusCleanup(); FocusCleanup = null; }
								if (Ok) { ResInput(Val); } else { RejInput(Val); }
							};
							Input.addEventListener("change", function() {
								var FilesList = Input.files ? Array.from(Input.files) : [];
								if (FilesList.length > 0) { DoneInput(true, FilesList); }
								else { DoneInput(false, new DOMException("User cancelled file selection", "AbortError")); }
							}, ({ "once": true }));
							Input.addEventListener("cancel", function() {
								DoneInput(false, new DOMException("User cancelled file selection", "AbortError"));
							}, ({ "once": true }));
							var OnWindowFocus = function() {
								clearTimeout(FocusTimer);
								FocusTimer = setTimeout(function() {
									if (!SettledInput) {
										var FilesList = Input.files ? Array.from(Input.files) : [];
										if (FilesList.length > 0) { DoneInput(true, FilesList); }
										else { DoneInput(false, new DOMException("User cancelled file selection", "AbortError")); }
									}
								}, 400);
							};
							window.addEventListener("focus", OnWindowFocus, ({ "once": true }));
							FocusCleanup = function() {
								clearTimeout(FocusTimer);
								window.removeEventListener("focus", OnWindowFocus);
							};
							document.body.appendChild(Input);
							Input.click();
						});
					};

					var ShowActivationPrompt = function() {
						if (typeof HTMLDialogElement === "undefined") {
							Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": "File picker requires user activation" }));
							return;
						}
						var ActionLabel = ModeName === "save" ? "Save File" : (ModeName === "directory" ? "Select Folder" : "Select File");
						var HeadingText = String(Opts["title"] || "").trim() || ActionLabel;
						try {
							Dialog = document.createElement("dialog");
							Dialog.className = "ue-message-box ue-wasm-file-dialog";
							Dialog.setAttribute("aria-label", HeadingText);
							Dialog.style.cssText = "background:#1c1c1c;color:#ddd;border:1px solid #333;border-radius:10px;padding:20px 24px;max-width:440px;font:14px/1.5 system-ui,sans-serif;box-shadow:0 12px 36px rgba(0,0,0,0.65);";
							var Heading = document.createElement("h2");
							Heading.textContent = HeadingText;
							Heading.style.cssText = "margin:0 0 8px;font-size:18px;color:#fff;";
							var Body = document.createElement("p");
							Body.textContent = ModeName === "save"
								? "Click Save File to choose where to save the file."
								: (ModeName === "directory"
									? "Click Select Folder to choose a folder."
									: "Click Select File to choose file(s) from your device.");
							Body.style.cssText = "margin:0 0 18px;color:#b9c2d3;";
							var Buttons = document.createElement("div");
							Buttons.className = "ue-message-buttons";
							Buttons.style.cssText = "display:flex;justify-content:flex-end;gap:10px;";
							var CancelBtn = document.createElement("button");
							CancelBtn.type = "button";
							CancelBtn.textContent = "Cancel";
							CancelBtn.style.cssText = "font:inherit;padding:8px 16px;border-radius:6px;border:1px solid #444;background:#2a2a2a;color:#ddd;cursor:pointer;";
							CancelBtn.addEventListener("click", function() { Cancel(); });
							var ConfirmBtn = document.createElement("button");
							ConfirmBtn.type = "button";
							ConfirmBtn.textContent = ActionLabel;
							ConfirmBtn.dataset.action = ModeName;
							ConfirmBtn.autofocus = true;
							ConfirmBtn.style.cssText = "font:inherit;padding:8px 16px;border-radius:6px;border:1px solid #f0b429;background:#f0b429;color:#111;font-weight:600;cursor:pointer;";
							ConfirmBtn.addEventListener("click", function() {
								var P;
								try {
									// Synchronous call inside click preserves transient user activation.
									P = InvokePickerSync();
								} catch (SyncErr) {
									if (Dialog) { try { if (Dialog.open) { Dialog.close(); } Dialog.remove(); } catch (_) {} Dialog = null; }
									if (SyncErr && SyncErr.name === "AbortError") { Cancel(); }
									else { Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": String((SyncErr && SyncErr.message) || SyncErr || "Picker failed") })); }
									return;
								}
								if (Dialog) {
									try { if (Dialog.open) { Dialog.close(); } Dialog.remove(); } catch (_) {}
									Dialog = null;
								}
								HandlePickerPromise(P).catch(function(Err) {
									if (Err && Err.name === "AbortError") { Cancel(); }
									else { Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": String((Err && Err.message) || Err || "Picker failed") })); }
								});
							});
							Buttons.append(CancelBtn, ConfirmBtn);
							Dialog.append(Heading, Body, Buttons);
							Dialog.addEventListener("cancel", function(Ev) { Ev.preventDefault(); Cancel(); });
							document.body.appendChild(Dialog);
							Dialog.showModal();
						} catch (DlgErr) {
							Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": String((DlgErr && DlgErr.message) || DlgErr || "Dialog unavailable") }));
						}
					};

					var HasActivationApi = typeof navigator !== "undefined" && !!navigator.userActivation;
					var IsActivated = HasActivationApi ? !!navigator.userActivation.isActive : true;
					if (!IsActivated) {
						ShowActivationPrompt();
						return;
					}
					try {
						var PickerPromise = InvokePickerSync();
						HandlePickerPromise(PickerPromise).catch(function(Err) {
							if (Err && Err.name === "AbortError") {
								Cancel();
							} else if (Err && (Err.name === "NotAllowedError" || Err.name === "SecurityError")) {
								ShowActivationPrompt();
							} else {
								Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": String((Err && Err.message) || Err || "Picker failed") }));
							}
						});
					} catch (Err) {
						if (Err && Err.name === "AbortError") {
							Cancel();
						} else if (Err && (Err.name === "NotAllowedError" || Err.name === "SecurityError")) {
							ShowActivationPrompt();
						} else {
							Finish(({ "success": false, "cancelled": false, "files": [], "directoryHandleId": 0, "directoryName": "", "error": String((Err && Err.message) || Err || "Picker failed") }));
						}
					}
				});
			});
		};
	}

	var ModeName = Mode === 1 ? "save" : (Mode === 2 ? "directory" : "open");
	var Opts = ({
		"title": TitlePtr ? UTF8ToString(Number(TitlePtr)) : "",
		"defaultFile": DefaultFilePtr ? UTF8ToString(Number(DefaultFilePtr)) : "",
		"defaultPath": DefaultPathPtr ? UTF8ToString(Number(DefaultPathPtr)) : "",
		"fileTypes": FileTypesPtr ? UTF8ToString(Number(FileTypesPtr)) : "",
		"multiple": !!(Flags & 1),
		"readWrite": !!(Flags & 2)
	});
	State["runFileDialog"](ModeName, Opts, function(Res) {
		writeDone(State["serializeResult"](Res));
	});
});

/** Main thread: streams up to NumBytes from HandleId at Offset into OutBuffer without loading the whole file. */
EM_JS(void, WasmFileDialog_ReadPickedChunk, (int HandleId, double Offset, double OutBuffer, double NumBytes, double OutReadBytesAddr, double OutDoneAddr), {
	var getU8 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAPU8.buffer) ? new Uint8Array(wasmMemory.buffer) : HEAPU8;
	};
	var getI32 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAP32.buffer) ? new Int32Array(wasmMemory.buffer) : HEAP32;
	};
	var getF64 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAPF64.buffer) ? new Float64Array(wasmMemory.buffer) : HEAPF64;
	};
	var Finish = function(Count) {
		getF64()[Number(OutReadBytesAddr) / 8] = Count;
		var I32 = getI32();
		var Idx = Number(OutDoneAddr) / 4;
		Atomics.store(I32, Idx, 1);
		if (typeof Atomics.notify === "function") {
			try { Atomics.notify(I32, Idx, 1); } catch (_) {}
		}
	};
	var State = (typeof Module !== "undefined") ? Module["ueWasmFileDialogs"] : null;
	if (!State || !State["pickedFiles"]) { Finish(-1); return; }
	var Entry = State["pickedFiles"].get(HandleId | 0);
	if (!Entry || Entry["kind"] === "directory") { Finish(-1); return; }
	(async function() {
		try {
			var FileObj = Entry["file"] || (Entry["handle"] && typeof Entry["handle"].getFile === "function" ? await Entry["handle"].getFile() : null);
			if (!FileObj) { Finish(-1); return; }
			Entry["file"] = FileObj;
			var Start = Math.max(0, Math.floor(Number(Offset) || 0));
			var Wanted = Math.max(0, Math.floor(Number(NumBytes) || 0));
			var End = Math.min(Number(FileObj.size) || 0, Start + Wanted);
			if (End <= Start) { Finish(0); return; }
			var Ab = await FileObj.slice(Start, End).arrayBuffer();
			var Bytes = new Uint8Array(Ab);
			// Re-acquire view after await in case Wasm linear memory grew.
			getU8().set(Bytes, Number(OutBuffer));
			Finish(Bytes.byteLength);
		} catch (_) {
			Finish(-1);
		}
	})();
});

/** Main thread: streams NumBytes from InBuffer into writable HandleId at Offset (FileSystemWritableFileStream or Blob buffer). */
EM_JS(void, WasmFileDialog_WritePickedChunk, (int HandleId, double Offset, double InBuffer, double NumBytes, double OutOkAddr, double OutDoneAddr), {
	var getU8 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAPU8.buffer) ? new Uint8Array(wasmMemory.buffer) : HEAPU8;
	};
	var getI32 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAP32.buffer) ? new Int32Array(wasmMemory.buffer) : HEAP32;
	};
	var Finish = function(Ok) {
		var I32 = getI32();
		I32[Number(OutOkAddr) / 4] = Ok ? 1 : 0;
		var Idx = Number(OutDoneAddr) / 4;
		Atomics.store(I32, Idx, 1);
		if (typeof Atomics.notify === "function") {
			try { Atomics.notify(I32, Idx, 1); } catch (_) {}
		}
	};
	var State = (typeof Module !== "undefined") ? Module["ueWasmFileDialogs"] : null;
	if (!State || !State["pickedFiles"]) { Finish(false); return; }
	var Entry = State["pickedFiles"].get(HandleId | 0);
	if (!Entry || !Entry["writableFlag"]) { Finish(false); return; }
	var Pos = Math.max(0, Math.floor(Number(Offset) || 0));
	var Len = Math.max(0, Math.floor(Number(NumBytes) || 0));
	if (Len === 0) { Finish(true); return; }
	// Copy synchronously out of SharedArrayBuffer-backed Wasm memory into a plain ArrayBuffer before any WebIDL call.
	var Start = Number(InBuffer);
	var Copy = new Uint8Array(Len);
	Copy.set(getU8().subarray(Start, Start + Len));
	if (Entry["downloadFallback"]) {
		if (Pos === Number(Entry["size"]) && (!Entry["writes"] || Entry["writes"].length === 0)) {
			Entry["seqChunks"].push(Copy);
			Entry["size"] = Pos + Len;
		} else {
			Entry["writes"].push(({ "offset": Pos, "data": Copy }));
			Entry["size"] = Math.max(Number(Entry["size"]) || 0, Pos + Len);
		}
		Finish(true);
		return;
	}
	var Writable = Entry["writable"];
	if (!Writable || typeof Writable.write !== "function") { Finish(false); return; }
	(async function() {
		try {
			await Writable.write(({ "type": "write", "position": Pos, "data": Copy }));
			Entry["size"] = Math.max(Number(Entry["size"]) || 0, Pos + Len);
			Finish(true);
		} catch (_) {
			Finish(false);
		}
	})();
});

/** Main thread: commits and closes HandleId (triggering <a download> in Blob fallback mode) and releases the handle. */
EM_JS(void, WasmFileDialog_ClosePickedFile, (int HandleId, double OutOkAddr, double OutDoneAddr), {
	var getI32 = function() {
		return (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAP32.buffer) ? new Int32Array(wasmMemory.buffer) : HEAP32;
	};
	var Finish = function(Ok) {
		var I32 = getI32();
		I32[Number(OutOkAddr) / 4] = Ok ? 1 : 0;
		var Idx = Number(OutDoneAddr) / 4;
		Atomics.store(I32, Idx, 1);
		if (typeof Atomics.notify === "function") {
			try { Atomics.notify(I32, Idx, 1); } catch (_) {}
		}
	};
	var State = (typeof Module !== "undefined") ? Module["ueWasmFileDialogs"] : null;
	if (!State || !State["pickedFiles"]) { Finish(false); return; }
	var Entry = State["pickedFiles"].get(HandleId | 0);
	if (!Entry) { Finish(false); return; }
	State["pickedFiles"].delete(HandleId | 0);
	if (Entry["downloadFallback"]) {
		try {
			var Seq = Entry["seqChunks"] || [];
			var Writes = Entry["writes"] || [];
			var BlobParts = Seq;
			if (Writes.length > 0) {
				var TotalSize = Math.max(0, Math.floor(Number(Entry["size"]) || 0));
				var Assembled = new Uint8Array(TotalSize);
				var Cursor = 0;
				for (var i = 0; i < Seq.length; ++i) {
					Assembled.set(Seq[i], Cursor);
					Cursor += Seq[i].byteLength;
				}
				for (var j = 0; j < Writes.length; ++j) {
					Assembled.set(Writes[j]["data"], Writes[j]["offset"]);
				}
				BlobParts = [Assembled];
			}
			var OutBlob = new Blob(BlobParts, ({ "type": "application/octet-stream" }));
			if (typeof document !== "undefined" && document.body && typeof URL !== "undefined" && typeof URL.createObjectURL === "function") {
				var BlobUrl = URL.createObjectURL(OutBlob);
				var Link = document.createElement("a");
				Link.href = BlobUrl;
				Link.download = String(Entry["name"] || "download.bin");
				Link.style.display = "none";
				document.body.appendChild(Link);
				Link.click();
				Link.remove();
				setTimeout(function() { try { URL.revokeObjectURL(BlobUrl); } catch (_) {} }, 1000);
			}
			Entry["seqChunks"] = null;
			Entry["writes"] = null;
			Finish(true);
		} catch (_) {
			Finish(false);
		}
		return;
	}
	var Writable = Entry["writable"];
	Entry["writable"] = null;
	if (!Writable || typeof Writable.close !== "function") {
		Finish(true);
		return;
	}
	(async function() {
		try {
			await Writable.close();
			Finish(true);
		} catch (_) {
			Finish(false);
		}
	})();
});

/** Main thread: returns the picked file's byte size and UTF-8 leaf name (caller frees the UTF-8 buffer). */
EM_JS(void, WasmFileDialog_GetPickedFileInfo, (int HandleId, double OutSizeAddr, double OutNamePtrAddr), {
	var F64 = (typeof wasmMemory !== "undefined" && wasmMemory.buffer !== HEAPF64.buffer) ? new Float64Array(wasmMemory.buffer) : HEAPF64;
	F64[Number(OutSizeAddr) / 8] = -1;
	F64[Number(OutNamePtrAddr) / 8] = 0;
	var State = (typeof Module !== "undefined") ? Module["ueWasmFileDialogs"] : null;
	if (!State || !State["pickedFiles"]) { return; }
	var Entry = State["pickedFiles"].get(HandleId | 0);
	if (!Entry || Entry["kind"] === "directory") { return; }
	F64[Number(OutSizeAddr) / 8] = Number(Entry["size"]) || 0;
	F64[Number(OutNamePtrAddr) / 8] = Number(stringToNewUTF8(String(Entry["name"] || "")));
});

namespace
{
	struct FWasmAsyncFileDialogOp
	{
		FWasmFileDialogOptions Options;
		TFunction<void(FWasmFileDialogResult)> OnComplete;
		int32 Mode = 0;
		int32 Flags = 0;
		TArray<ANSICHAR> TitleUtf8;
		TArray<ANSICHAR> DefaultFileUtf8;
		TArray<ANSICHAR> DefaultPathUtf8;
		TArray<ANSICHAR> FileTypesUtf8;
		double PayloadPtr = 0.0;
		alignas(4) std::atomic<int32> Ready{ 0 };
	};

	alignas(4) std::atomic<int32> GPendingAsyncDialogs{ 0 };
	static_assert(sizeof(std::atomic<int32>) == sizeof(int32) && std::atomic<int32>::is_always_lock_free, "atomic int32 required for Atomics.store");
	FCriticalSection GAsyncDialogsLock;
	TArray<TSharedPtr<FWasmAsyncFileDialogOp>> GAsyncDialogs;

	bool HasInteractiveBrowserDom()
	{
		if (FApp::IsUnattended() || IsRunningCommandlet())
		{
			return false;
		}
		int HasDom = 0;
		if (emscripten_is_main_runtime_thread())
		{
			HasDom = WasmFileDialog_HasDom();
		}
		else
		{
			emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
				[](void* Out) { *static_cast<int*>(Out) = WasmFileDialog_HasDom(); }, &HasDom);
		}
		return HasDom != 0;
	}

	bool CanWaitForBrowserMainThread()
	{
		return !emscripten_is_main_runtime_thread() && HasInteractiveBrowserDom();
	}

	void WaitForMainThreadFlag(std::atomic<int32>& DoneFlag)
	{
		while (DoneFlag.load(std::memory_order_acquire) == 0)
		{
			emscripten_futex_wait(reinterpret_cast<volatile void*>(&DoneFlag), 0, 50.0);
		}
	}

	void PrepareForExternalDialog()
	{
		if (GWasmApplication)
		{
			GWasmApplication->NotifyExternalModalOpening();
		}
	}

	FString PercentDecodeUTF8(const FString& Encoded)
	{
		if (Encoded.IsEmpty())
		{
			return FString();
		}
		FTCHARToUTF8 Utf8(*Encoded);
		const ANSICHAR* Src = Utf8.Get();
		const int32 Len = Utf8.Length();
		TArray<ANSICHAR> Out;
		Out.Reserve(Len + 1);
		auto HexVal = [](ANSICHAR C) -> int32
		{
			if (C >= '0' && C <= '9') { return C - '0'; }
			if (C >= 'a' && C <= 'f') { return 10 + (C - 'a'); }
			if (C >= 'A' && C <= 'F') { return 10 + (C - 'A'); }
			return -1;
		};
		for (int32 i = 0; i < Len; ++i)
		{
			if (Src[i] == '%' && i + 2 < Len)
			{
				const int32 Hi = HexVal(Src[i + 1]);
				const int32 Lo = HexVal(Src[i + 2]);
				if (Hi >= 0 && Lo >= 0)
				{
					Out.Add(static_cast<ANSICHAR>((Hi << 4) | Lo));
					i += 2;
					continue;
				}
			}
			Out.Add(Src[i]);
		}
		Out.Add('\0');
		return FString(UTF8_TO_TCHAR(Out.GetData()));
	}

	FString SanitizePickedFilename(const FString& Name)
	{
		const FString Clean = FPaths::GetCleanFilename(Name);
		FString Out;
		Out.Reserve(FMath::Min(Clean.Len(), 128));
		for (int32 i = 0; i < Clean.Len() && Out.Len() < 128; ++i)
		{
			const TCHAR C = Clean[i];
			if (C < 32 || C == TEXT('/') || C == TEXT('\\') || C == TEXT(':') || C == TEXT('*') ||
				C == TEXT('?') || C == TEXT('"') || C == TEXT('<') || C == TEXT('>') || C == TEXT('|'))
			{
				Out.AppendChar(TEXT('_'));
			}
			else
			{
				Out.AppendChar(C);
			}
		}
		if (Out.IsEmpty() || Out == TEXT(".") || Out == TEXT(".."))
		{
			Out = TEXT("picked_file");
		}
		return Out;
	}

	bool EnsureDirectoryTreePOSIX(const FString& AbsDir)
	{
		if (AbsDir.IsEmpty() || AbsDir == TEXT("/"))
		{
			return true;
		}
		int32 Slash = INDEX_NONE;
		if (AbsDir.FindLastChar(TEXT('/'), Slash) && Slash > 0)
		{
			if (!EnsureDirectoryTreePOSIX(AbsDir.Left(Slash)))
			{
				return false;
			}
		}
		return mkdir(TCHAR_TO_UTF8(*AbsDir), 0777) == 0 || errno == EEXIST;
	}

	void StoreUtf8Buffer(const FString& Str, TArray<ANSICHAR>& OutBuf)
	{
		const FTCHARToUTF8 Conv(*Str);
		OutBuf.SetNumUninitialized(Conv.Length() + 1);
		if (Conv.Length() > 0)
		{
			FMemory::Memcpy(OutBuf.GetData(), Conv.Get(), static_cast<SIZE_T>(Conv.Length()));
		}
		OutBuf[Conv.Length()] = '\0';
	}

	FWasmFileDialogResult ParseDialogPayload(const char* PayloadBuffer, const FWasmFileDialogOptions& Options, bool bMaterializeNow)
	{
		FWasmFileDialogResult Result;
		if (!PayloadBuffer || !*PayloadBuffer)
		{
			Result.ErrorMessage = TEXT("Empty file dialog payload");
			return Result;
		}
		const FString Payload = UTF8_TO_TCHAR(PayloadBuffer);
		TArray<FString> Lines;
		Payload.ParseIntoArrayLines(Lines, false);
		if (Lines.Num() == 0)
		{
			return Result;
		}
		TArray<FString> Header;
		Lines[0].ParseIntoArray(Header, TEXT("\t"), false);
		if (Header.Num() >= 5)
		{
			Result.bSuccess = FCString::Atoi(*Header[0]) != 0;
			Result.bCancelled = FCString::Atoi(*Header[1]) != 0;
			Result.DirectoryHandleId = FCString::Atoi(*Header[2]);
			Result.DirectoryName = PercentDecodeUTF8(Header[3]);
			Result.ErrorMessage = PercentDecodeUTF8(Header[4]);
		}
		for (int32 i = 1; i < Lines.Num(); ++i)
		{
			if (Lines[i].IsEmpty())
			{
				continue;
			}
			TArray<FString> Cols;
			Lines[i].ParseIntoArray(Cols, TEXT("\t"), false);
			if (Cols.Num() < 6)
			{
				continue;
			}
			FWasmPickedFileInfo& Info = Result.Files.AddDefaulted_GetRef();
			Info.HandleId = FCString::Atoi(*Cols[0]);
			Info.FileSize = FCString::Atoi64(*Cols[1]);
			Info.bWritable = FCString::Atoi(*Cols[2]) != 0;
			Info.bDownloadFallback = FCString::Atoi(*Cols[3]) != 0;
			Info.FileName = PercentDecodeUTF8(Cols[4]);
			Info.RelativePath = PercentDecodeUTF8(Cols[5]);
			if (bMaterializeNow && Options.bMaterializeToWasmFS && !Info.bWritable &&
				Info.HandleId > 0 && Info.FileSize >= 0 && Info.FileSize <= Options.MaxMaterializeBytes)
			{
				FWasmPlatformApplicationMisc::MaterializePickedFileToWasmFS(Info.HandleId, Info.MaterializedPath, Options.MaxMaterializeBytes);
			}
		}
		return Result;
	}

	void DrainAsyncFileDialogs()
	{
		if (GPendingAsyncDialogs.exchange(0, std::memory_order_acq_rel) == 0)
		{
			return;
		}
		TArray<TSharedPtr<FWasmAsyncFileDialogOp>> Completed;
		{
			FScopeLock Lock(&GAsyncDialogsLock);
			for (int32 Index = GAsyncDialogs.Num() - 1; Index >= 0; --Index)
			{
				TSharedPtr<FWasmAsyncFileDialogOp>& Op = GAsyncDialogs[Index];
				if (Op->Ready.load(std::memory_order_acquire) != 0)
				{
					Completed.Add(Op);
					GAsyncDialogs.RemoveAt(Index);
				}
			}
		}
		for (int32 Index = Completed.Num() - 1; Index >= 0; --Index)
		{
			const TSharedPtr<FWasmAsyncFileDialogOp>& Op = Completed[Index];
			char* PayloadBuffer = reinterpret_cast<char*>(static_cast<UPTRINT>(Op->PayloadPtr));
			FWasmFileDialogResult Result;
			if (PayloadBuffer)
			{
				Result = ParseDialogPayload(PayloadBuffer, Op->Options, !emscripten_is_main_runtime_thread());
				free(PayloadBuffer);
			}
			else
			{
				Result.ErrorMessage = TEXT("File dialog unavailable");
			}
			if (Op->OnComplete)
			{
				Op->OnComplete(MoveTemp(Result));
			}
		}
	}

	bool RunFileDialogBlocking(int32 Mode, const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult)
	{
		OutResult = FWasmFileDialogResult();
		if (!CanWaitForBrowserMainThread())
		{
			OutResult.ErrorMessage = TEXT("File dialog requires an interactive browser worker");
			return false;
		}
		PrepareForExternalDialog();

		struct FBlockingDialogState
		{
			int32 Mode = 0;
			int32 Flags = 0;
			TArray<ANSICHAR> TitleUtf8;
			TArray<ANSICHAR> DefaultFileUtf8;
			TArray<ANSICHAR> DefaultPathUtf8;
			TArray<ANSICHAR> FileTypesUtf8;
			double PayloadPtr = 0.0;
			alignas(4) std::atomic<int32> Ready{ 0 };
		};
		FBlockingDialogState State;
		State.Mode = Mode;
		State.Flags = (Options.bMultiple ? 1 : 0) | (Options.bReadWrite ? 2 : 0);
		StoreUtf8Buffer(Options.DialogTitle, State.TitleUtf8);
		StoreUtf8Buffer(Options.DefaultFile, State.DefaultFileUtf8);
		StoreUtf8Buffer(Options.DefaultPath, State.DefaultPathUtf8);
		StoreUtf8Buffer(Options.FileTypes, State.FileTypesUtf8);

		const int Queued = emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
			[](void* Arg)
			{
				FBlockingDialogState* S = static_cast<FBlockingDialogState*>(Arg);
				WasmFileDialog_RunOnMainThread(
					S->Mode,
					static_cast<double>(reinterpret_cast<UPTRINT>(S->TitleUtf8.GetData())),
					static_cast<double>(reinterpret_cast<UPTRINT>(S->DefaultFileUtf8.GetData())),
					static_cast<double>(reinterpret_cast<UPTRINT>(S->DefaultPathUtf8.GetData())),
					static_cast<double>(reinterpret_cast<UPTRINT>(S->FileTypesUtf8.GetData())),
					S->Flags,
					static_cast<double>(reinterpret_cast<UPTRINT>(&S->PayloadPtr)),
					static_cast<double>(reinterpret_cast<UPTRINT>(&S->Ready)),
					0.0);
			}, &State);
		if (!Queued)
		{
			OutResult.ErrorMessage = TEXT("Failed to proxy file dialog to browser main thread");
			return false;
		}
		WaitForMainThreadFlag(State.Ready);
		char* PayloadBuffer = reinterpret_cast<char*>(static_cast<UPTRINT>(State.PayloadPtr));
		if (PayloadBuffer)
		{
			OutResult = ParseDialogPayload(PayloadBuffer, Options, true);
			free(PayloadBuffer);
		}
		return OutResult.bSuccess;
	}

	void RunFileDialogAsyncImpl(int32 Mode, const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete)
	{
		if (!OnComplete)
		{
			return;
		}
		if (!HasInteractiveBrowserDom())
		{
			FWasmFileDialogResult Result;
			Result.ErrorMessage = TEXT("File dialog unavailable in unattended or headless environment");
			OnComplete(MoveTemp(Result));
			return;
		}
		PrepareForExternalDialog();

		TSharedPtr<FWasmAsyncFileDialogOp> Op = MakeShared<FWasmAsyncFileDialogOp>();
		Op->Options = Options;
		Op->OnComplete = MoveTemp(OnComplete);
		Op->Mode = Mode;
		Op->Flags = (Options.bMultiple ? 1 : 0) | (Options.bReadWrite ? 2 : 0);
		StoreUtf8Buffer(Options.DialogTitle, Op->TitleUtf8);
		StoreUtf8Buffer(Options.DefaultFile, Op->DefaultFileUtf8);
		StoreUtf8Buffer(Options.DefaultPath, Op->DefaultPathUtf8);
		StoreUtf8Buffer(Options.FileTypes, Op->FileTypesUtf8);

		{
			FScopeLock Lock(&GAsyncDialogsLock);
			GAsyncDialogs.Add(Op);
		}

		// Raw pointer stays valid because Op is retained in GAsyncDialogs until Ready == 1 is drained on the game thread.
		FWasmAsyncFileDialogOp* OpRaw = Op.Get();
		auto InvokeOnMain = [](void* Arg)
		{
			FWasmAsyncFileDialogOp* S = static_cast<FWasmAsyncFileDialogOp*>(Arg);
			WasmFileDialog_RunOnMainThread(
				S->Mode,
				static_cast<double>(reinterpret_cast<UPTRINT>(S->TitleUtf8.GetData())),
				static_cast<double>(reinterpret_cast<UPTRINT>(S->DefaultFileUtf8.GetData())),
				static_cast<double>(reinterpret_cast<UPTRINT>(S->DefaultPathUtf8.GetData())),
				static_cast<double>(reinterpret_cast<UPTRINT>(S->FileTypesUtf8.GetData())),
				S->Flags,
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->PayloadPtr)),
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->Ready)),
				static_cast<double>(reinterpret_cast<UPTRINT>(&GPendingAsyncDialogs)));
		};

		if (emscripten_is_main_runtime_thread())
		{
			InvokeOnMain(OpRaw);
		}
		else if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), InvokeOnMain, OpRaw))
		{
			TFunction<void(FWasmFileDialogResult)> Callback;
			{
				FScopeLock Lock(&GAsyncDialogsLock);
				GAsyncDialogs.Remove(Op);
				Callback = MoveTemp(Op->OnComplete);
			}
			if (Callback)
			{
				FWasmFileDialogResult Result;
				Result.ErrorMessage = TEXT("Failed to proxy async file dialog to browser main thread");
				Callback(MoveTemp(Result));
			}
		}
	}
}

GenericApplication* FWasmPlatformApplicationMisc::CreateApplication()
{
	GWasmApplication = new FWasmApplication();
	return GWasmApplication;
}

void FWasmPlatformApplicationMisc::PumpMessages(bool bFromMainLoop)
{
	if (bFromMainLoop)
	{
		DrainAsyncFileDialogs();
		if (GWasmApplication)
		{
			GWasmApplication->PumpMessages(0.0f);
		}
	}
}

bool FWasmPlatformApplicationMisc::RequiresVirtualKeyboard()
{
	return FPlatformMisc::HasTouchPrimaryPointer() || FGenericPlatformApplicationMisc::RequiresVirtualKeyboard();
}

void FWasmPlatformApplicationMisc::SetPageTextField(EWasmPageTextField Field)
{
	if (GWasmApplication)
	{
		GWasmApplication->PageTextField = Field;
	}
}

float FWasmPlatformApplicationMisc::GetDPIScaleFactorAtPoint(float X, float Y)
{
	(void)X;
	(void)Y;
	return 1.0f;
}

bool FWasmPlatformApplicationMisc::OpenFileDialog(const void* ParentWindowHandle, const FString& DialogTitle, const FString& DefaultPath, const FString& DefaultFile, const FString& FileTypes, uint32 Flags, TArray<FString>& OutFilenames)
{
	(void)ParentWindowHandle;
	OutFilenames.Reset();

	FWasmFileDialogOptions Options;
	Options.DialogTitle = DialogTitle;
	Options.DefaultPath = DefaultPath;
	Options.DefaultFile = DefaultFile;
	Options.FileTypes = FileTypes;
	Options.bMultiple = (Flags & 0x01u) != 0;
	Options.bMaterializeToWasmFS = true;

	FWasmFileDialogResult Result;
	if (!OpenFileDialog(Options, Result) || !Result.bSuccess)
	{
		return false;
	}
	for (const FWasmPickedFileInfo& File : Result.Files)
	{
		if (!File.MaterializedPath.IsEmpty())
		{
			OutFilenames.Add(File.MaterializedPath);
		}
		else
		{
			OutFilenames.Add(FString::Printf(TEXT("/wasm-picked/%d/%s"), File.HandleId, *File.FileName));
		}
	}
	return OutFilenames.Num() > 0;
}

bool FWasmPlatformApplicationMisc::SaveFileDialog(const void* ParentWindowHandle, const FString& DialogTitle, const FString& DefaultPath, const FString& DefaultFile, const FString& FileTypes, uint32 Flags, TArray<FString>& OutFilenames)
{
	(void)ParentWindowHandle;
	(void)Flags;
	OutFilenames.Reset();

	FWasmFileDialogOptions Options;
	Options.DialogTitle = DialogTitle;
	Options.DefaultPath = DefaultPath;
	Options.DefaultFile = DefaultFile;
	Options.FileTypes = FileTypes;
	Options.bMaterializeToWasmFS = false;

	FWasmFileDialogResult Result;
	if (!SaveFileDialog(Options, Result) || !Result.bSuccess)
	{
		return false;
	}
	for (const FWasmPickedFileInfo& File : Result.Files)
	{
		OutFilenames.Add(FString::Printf(TEXT("/wasm-picked/%d/%s"), File.HandleId, *File.FileName));
	}
	return OutFilenames.Num() > 0;
}

bool FWasmPlatformApplicationMisc::OpenDirectoryDialog(const void* ParentWindowHandle, const FString& DialogTitle, const FString& DefaultPath, FString& OutFolderName)
{
	(void)ParentWindowHandle;
	OutFolderName.Empty();

	FWasmFileDialogOptions Options;
	Options.DialogTitle = DialogTitle;
	Options.DefaultPath = DefaultPath;
	Options.bMaterializeToWasmFS = false;

	FWasmFileDialogResult Result;
	if (!OpenDirectoryDialog(Options, Result) || !Result.bSuccess)
	{
		return false;
	}
	OutFolderName = Result.DirectoryName;
	return true;
}

bool FWasmPlatformApplicationMisc::OpenFileDialog(const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult)
{
	return RunFileDialogBlocking(0, Options, OutResult);
}

bool FWasmPlatformApplicationMisc::SaveFileDialog(const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult)
{
	return RunFileDialogBlocking(1, Options, OutResult);
}

bool FWasmPlatformApplicationMisc::OpenDirectoryDialog(const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult)
{
	return RunFileDialogBlocking(2, Options, OutResult);
}

void FWasmPlatformApplicationMisc::OpenFileDialogAsync(const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete)
{
	RunFileDialogAsyncImpl(0, Options, MoveTemp(OnComplete));
}

void FWasmPlatformApplicationMisc::SaveFileDialogAsync(const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete)
{
	RunFileDialogAsyncImpl(1, Options, MoveTemp(OnComplete));
}

void FWasmPlatformApplicationMisc::OpenDirectoryDialogAsync(const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete)
{
	RunFileDialogAsyncImpl(2, Options, MoveTemp(OnComplete));
}

int64 FWasmPlatformApplicationMisc::ReadPickedFileChunk(int32 HandleId, uint64 Offset, void* OutBuffer, uint64 NumBytes)
{
	if (HandleId <= 0 || !OutBuffer)
	{
		return -1;
	}
	if (NumBytes == 0)
	{
		return 0;
	}
	if (!CanWaitForBrowserMainThread())
	{
		return -1;
	}
	struct FReadChunkState
	{
		int32 HandleId = 0;
		double Offset = 0.0;
		double OutBuffer = 0.0;
		double NumBytes = 0.0;
		double BytesRead = -1.0;
		alignas(4) std::atomic<int32> Done{ 0 };
	};
	FReadChunkState State;
	State.HandleId = HandleId;
	State.Offset = static_cast<double>(Offset);
	State.OutBuffer = static_cast<double>(reinterpret_cast<UPTRINT>(OutBuffer));
	State.NumBytes = static_cast<double>(NumBytes);

	const int Queued = emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg)
		{
			FReadChunkState* S = static_cast<FReadChunkState*>(Arg);
			WasmFileDialog_ReadPickedChunk(
				S->HandleId,
				S->Offset,
				S->OutBuffer,
				S->NumBytes,
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->BytesRead)),
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->Done)));
		}, &State);
	if (!Queued)
	{
		return -1;
	}
	WaitForMainThreadFlag(State.Done);
	return State.BytesRead >= 0.0 ? static_cast<int64>(State.BytesRead) : -1;
}

bool FWasmPlatformApplicationMisc::WritePickedFileChunk(int32 HandleId, uint64 Offset, const void* InBuffer, uint64 NumBytes)
{
	if (HandleId <= 0 || (!InBuffer && NumBytes > 0))
	{
		return false;
	}
	if (NumBytes == 0)
	{
		return true;
	}
	if (!CanWaitForBrowserMainThread())
	{
		return false;
	}
	struct FWriteChunkState
	{
		int32 HandleId = 0;
		double Offset = 0.0;
		double InBuffer = 0.0;
		double NumBytes = 0.0;
		alignas(4) int32 Ok = 0;
		alignas(4) std::atomic<int32> Done{ 0 };
	};
	FWriteChunkState State;
	State.HandleId = HandleId;
	State.Offset = static_cast<double>(Offset);
	State.InBuffer = static_cast<double>(reinterpret_cast<UPTRINT>(InBuffer));
	State.NumBytes = static_cast<double>(NumBytes);

	const int Queued = emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg)
		{
			FWriteChunkState* S = static_cast<FWriteChunkState*>(Arg);
			WasmFileDialog_WritePickedChunk(
				S->HandleId,
				S->Offset,
				S->InBuffer,
				S->NumBytes,
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->Ok)),
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->Done)));
		}, &State);
	if (!Queued)
	{
		return false;
	}
	WaitForMainThreadFlag(State.Done);
	return State.Ok != 0;
}

bool FWasmPlatformApplicationMisc::ClosePickedFile(int32 HandleId)
{
	if (HandleId <= 0 || !CanWaitForBrowserMainThread())
	{
		return false;
	}
	struct FCloseState
	{
		int32 HandleId = 0;
		alignas(4) int32 Ok = 0;
		alignas(4) std::atomic<int32> Done{ 0 };
	};
	FCloseState State;
	State.HandleId = HandleId;

	const int Queued = emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg)
		{
			FCloseState* S = static_cast<FCloseState*>(Arg);
			WasmFileDialog_ClosePickedFile(
				S->HandleId,
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->Ok)),
				static_cast<double>(reinterpret_cast<UPTRINT>(&S->Done)));
		}, &State);
	if (!Queued)
	{
		return false;
	}
	WaitForMainThreadFlag(State.Done);
	return State.Ok != 0;
}

bool FWasmPlatformApplicationMisc::MaterializePickedFileToWasmFS(int32 HandleId, FString& OutWasmFSPath, int64 MaxBytes)
{
	OutWasmFSPath.Empty();
	if (HandleId <= 0 || MaxBytes < 0 || !CanWaitForBrowserMainThread())
	{
		return false;
	}
	struct FInfoArgs
	{
		int32 HandleId = 0;
		double FileSize = -1.0;
		double NamePtr = 0.0;
	};
	FInfoArgs Args;
	Args.HandleId = HandleId;
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg)
		{
			FInfoArgs* A = static_cast<FInfoArgs*>(Arg);
			WasmFileDialog_GetPickedFileInfo(
				A->HandleId,
				static_cast<double>(reinterpret_cast<UPTRINT>(&A->FileSize)),
				static_cast<double>(reinterpret_cast<UPTRINT>(&A->NamePtr)));
		}, &Args);

	FString FileName;
	char* NameBuf = reinterpret_cast<char*>(static_cast<UPTRINT>(Args.NamePtr));
	if (NameBuf)
	{
		FileName = UTF8_TO_TCHAR(NameBuf);
		free(NameBuf);
	}
	if (Args.FileSize < 0.0)
	{
		return false;
	}
	const int64 FileSize = static_cast<int64>(Args.FileSize);
	if (FileSize > MaxBytes)
	{
		UE_LOG(LogWasmFileDialog, Log, TEXT("Picked file %s (%lld bytes) exceeds WasmFS materialization limit (%lld bytes); stream via ReadPickedFileChunk(HandleId=%d)"),
			*FileName, FileSize, MaxBytes, HandleId);
		return false;
	}
	const FString SanitizedName = SanitizePickedFilename(FileName);
	const FString DirPath = FString::Printf(TEXT("/wasm-picked/%d"), HandleId);
	if (!EnsureDirectoryTreePOSIX(DirPath))
	{
		return false;
	}
	const FString DestPath = DirPath / SanitizedName;
	const int Fd = open(TCHAR_TO_UTF8(*DestPath), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (Fd < 0)
	{
		UE_LOG(LogWasmFileDialog, Warning, TEXT("Failed to open %s for materialization (errno %d)"), *DestPath, errno);
		return false;
	}
	constexpr int64 ChunkBytes = 1024LL * 1024LL;
	TArray<uint8> Scratch;
	if (FileSize > 0)
	{
		Scratch.SetNumUninitialized(static_cast<int32>(FMath::Min<int64>(FileSize, ChunkBytes)));
	}
	int64 Offset = 0;
	bool bOk = true;
	while (Offset < FileSize)
	{
		const int64 ToRead = FMath::Min<int64>(ChunkBytes, FileSize - Offset);
		const int64 Got = ReadPickedFileChunk(HandleId, static_cast<uint64>(Offset), Scratch.GetData(), static_cast<uint64>(ToRead));
		if (Got <= 0)
		{
			bOk = false;
			break;
		}
		int64 Written = 0;
		while (Written < Got)
		{
			const ssize_t W = write(Fd, Scratch.GetData() + Written, static_cast<size_t>(Got - Written));
			if (W <= 0)
			{
				bOk = false;
				break;
			}
			Written += static_cast<int64>(W);
		}
		if (!bOk)
		{
			break;
		}
		Offset += Got;
	}
	close(Fd);
	if (!bOk)
	{
		unlink(TCHAR_TO_UTF8(*DestPath));
		return false;
	}
	OutWasmFSPath = DestPath;
	return true;
}

// The display is the canvas.
// Report the canvas instead of the null application's work area (r.SetRes, 1280x720 at start-up): with the
// null metrics UGameEngine::DetermineGameWindowResolution found the page's -resx=1920 -resy=1080 larger than the
// "desktop" and picked a convenient windowed size, so the game rendered and presented 888x500 on a 1920x1080 canvas.
void FDisplayMetrics::RebuildDisplayMetrics(FDisplayMetrics& OutDisplayMetrics)
{
	FNullPlatformDisplayMetrics::RebuildDisplayMetrics(OutDisplayMetrics);
	int Packed = 0;
	if (emscripten_is_main_runtime_thread())
	{
		Packed = WasmPlatformApplicationMisc_CanvasSize();
	}
	else
	{
		emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
			[](void* Out) { *static_cast<int*>(Out) = WasmPlatformApplicationMisc_CanvasSize(); }, &Packed);
	}
	const int32 Width = Packed & 0xFFFF;
	const int32 Height = (Packed >> 16) & 0xFFFF;
	if (Width > 0 && Height > 0)
	{
		OutDisplayMetrics.PrimaryDisplayWidth = Width;
		OutDisplayMetrics.PrimaryDisplayHeight = Height;
		OutDisplayMetrics.PrimaryDisplayWorkAreaRect = FPlatformRect(0, 0, Width, Height);
		OutDisplayMetrics.VirtualDisplayRect = FPlatformRect(0, 0, Width, Height);
	}
}
