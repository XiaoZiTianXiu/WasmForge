// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmApplication.h"
#include "WasmClipboard.h"
#include "WasmGamepad.h"
#include "WasmTextInputMethodSystem.h"
#include "Features/IModularFeatures.h"
#include "GenericPlatform/GenericWindowDefinition.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "IInputDevice.h"
#include "IInputDeviceModule.h"
#include "Logging/LogMacros.h"
#include <atomic>
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

DEFINE_LOG_CATEGORY_STATIC(LogWasmInput, Log, All);

static TAutoConsoleVariable<int32> CVarWasmInputLog(TEXT("Wasm.InputLog"), 0,
	TEXT("1: log every keyboard, mouse and wheel event the Wasm application hands to Slate (P5.6 verification)"));

static TAutoConsoleVariable<int32> CVarWasmEscapeOnPointerLockLoss(TEXT("Wasm.EscapeOnPointerLockLoss"), 1,
	TEXT("1: when the browser ends pointer lock while the game still has the mouse captured (the player pressed Escape, which ")
	TEXT("the browser keeps for itself), the game gets an Escape press, so 'Escape opens the pause menu' takes one press. So does ")
	TEXT("a focus loss while the browser refused the game's lock (UE-411838). 0: off"));

/**
 * Main thread: canvas pixels per CSS pixel (event coordinates are CSS pixels, the canvas is sized in device pixels). The page's
 * own factor, Module.canvasScale: the number wasm-loader.js sized the canvas with, set before the engine starts. A turn of the
 * phone before the engine reads it does not change it, while the canvas's width-to-CSS-width ratio does (a portrait buffer
 * under a landscape box gave 0.46, UE-411884). That ratio is only the fallback for a page that sets no factor (or not a finite
 * positive number), returned negated so the caller can say which source it used.
 */
EM_JS(double, WasmApplication_CanvasScale, (), {
	var Page = (typeof Module !== "undefined") ? Module["canvasScale"] : undefined;
	if (typeof Page === "number" && isFinite(Page) && Page > 0) { return Page; }
	var Canvas = (typeof Module !== "undefined" && Module["canvas"]) ? Module["canvas"] : null;
	var Ratio = (Canvas && Canvas.clientWidth > 0 && Canvas.width > 0) ? Canvas.width / Canvas.clientWidth : 1.0;
	return -Ratio;
});

/** Main thread: the 3D scene's share of the canvas's resolution (wasm-loader.js Module.sceneScale: a touch screen's canvas is denser than its scene), 1 without one */
EM_JS(double, WasmApplication_SceneScale, (), {
	var Scale = (typeof Module !== "undefined") ? Module["sceneScale"] : undefined;
	return (typeof Scale === "number" && isFinite(Scale) && Scale > 0 && Scale < 1) ? Scale : 1.0;
});

/** Main thread: sizes the canvas to its CSS size at Scale device pixels per CSS pixel (a rotation, a window resize), packed as width | height << 16.
 *  Rounded as wasm-loader.js rounds its first size, so a canvas the page sized stays as it is */
EM_JS(int, WasmApplication_ResizeCanvas, (double Scale), {
	var Canvas = (typeof Module !== "undefined" && Module["canvas"]) ? Module["canvas"] : null;
	if (!Canvas || Canvas.clientWidth <= 0 || Canvas.clientHeight <= 0) { return 0; }
	var Width = Math.max(1, Math.round(Canvas.clientWidth * Scale));
	var Height = Math.max(1, Math.round(Canvas.clientHeight * Scale));
	if (Canvas.width !== Width) { Canvas.width = Width; }
	if (Canvas.height !== Height) { Canvas.height = Height; }
	return (Width & 0xFFFF) | ((Height & 0xFFFF) << 16);
});

/**
 * Main thread: whether the game wants the mouse captured (Slate's high-precision mode). Sets the page hook's wanted flag
 * (index.html: its lock() and the canvas click take pointer lock only while wanted; wasm-play.js reads it for its menu),
 * takes pointer lock now when enabling (works within a click's user activation; otherwise the next click takes it) and
 * releases it when disabling, so a menu's cursor follows the pointer again. A release marks its exit as the game's own
 * (ueWebExitingLock), so the lock-loss watch below does not answer it with Escape.
 */
EM_JS(void, WasmApplication_SetPointerCapture, (int Enable), {
	if (typeof Module === "undefined") { return; }
	// Kept for a page hook installed later (index.html installs its default one on the first canvas click)
	Module["ueWebPageWanted"] = !!Enable;
	// a capture or a release ends a refused lock's state (WasmApplication_WatchLockLoss): the cursor is the engine's again
	if (Module["ueWebLockRefusedEnd"]) { Module["ueWebLockRefusedEnd"](); }
	var Page = Module["ueWebPage"];
	if (Page) { Page.wanted = !!Enable; }
	if (Enable) {
		if (Page && Page.lock) { Page.lock(); }
	} else if (document.pointerLockElement) {
		Module["ueWebExitingLock"] = true;
		document.exitPointerLock();
	}
});

/**
 * Main thread: counts pointer locks the browser ended while the game wanted the mouse captured (Escape: the browser ends
 * the lock itself and does not pass the key to the page), in the int at LostAddress, which the game thread reads each pump.
 * Decided here, in event order with the game's own exits (ueWebExitingLock) and its wanted flag (ueWebPageWanted), so no
 * proxied state on the game thread can be stale or matched to the wrong change.
 * A lock the browser refuses while the game wants the mouse captured (UE-411838) left the game captured with no lock: cursor
 * hidden, and a focus loss sent no Escape (no lock to end). Chrome refuses a lock without user activation once the player left
 * one with Escape (Resume by key: an Escape keydown gives no activation) and for about 1.3 s after that exit (Resume clicked at
 * once). The refusal is the rejected promise of the canvas's requestPointerLock() or a pointerlockerror, decided a task later so
 * a retry the page makes from its rejection handler (index.html: without unadjustedMovement, which Linux and macOS reject) is
 * waited for. Then the cursor shows, so the player sees a click is needed (the page's canvas click asks again), the refusal is
 * logged once, and a focus loss before a lock is taken counts as a lost lock, once. The refusal itself sends no Escape: after a
 * Resume by key every request is refused, so an Escape would reopen the pause menu each time the player closes it.
 * A blur with no refusal is not counted: the game is also captured with no lock before the player's first click (nothing was
 * lost), and on Alt+Tab with a lock Chrome clears the lock before blur and sends pointerlockchange after it (counted above).
 */
EM_JS(void, WasmApplication_WatchLockLoss, (int LostAddress), {
	if (typeof Module === "undefined" || Module["ueWebLockLossWatch"]) { return; }
	Module["ueWebLockLossWatch"] = true;
	var Canvas = Module["canvas"];
	var PendingRequests = 0;
	// a focus loss while a request was pending (or before its refusal was decided): counted if the request is refused
	var BlurredWhilePending = false;
	var DecisionsPending = 0;
	// a request that returned no promise (older implementations) is pending until its pointerlockchange or pointerlockerror
	var EventRequestPending = false;
	// ueWebLockRefused: 0 no refusal, 1 refused (a focus loss is a lost lock), 2 refused and that loss counted
	Module["ueWebLockRefused"] = 0;
	// The refusal's cursor is a class over the engine's own inline cursor style (which it keeps setting and caching), so the
	// engine's cursor needs no saving and is back as soon as the class goes
	if (Canvas && document.head && !document.getElementById("ue-lock-refused-style")) {
		var Style = document.createElement("style");
		Style.id = "ue-lock-refused-style";
		Style.textContent = "canvas.ue-lock-refused{cursor:default !important}";
		document.head.appendChild(Style);
	}
	Module["ueWebLockRefusedEnd"] = function() {
		Module["ueWebLockRefused"] = 0;
		// a capture, a release or a lock taken also ends a blur kept for a pending request: a later refusal is a new one
		BlurredWhilePending = false;
		if (Canvas) { Canvas.classList.remove("ue-lock-refused"); }
	};
	var Refused = function(Reason) {
		DecisionsPending++;
		setTimeout(function() {
			DecisionsPending--;
			if (PendingRequests > 0 || document.pointerLockElement || !Module["ueWebPageWanted"] || Module["ueWebLockRefused"]) {
				// no refusal to decide (a retry still pending is decided by its own rejection): a pending blur ends with the requests
				if (PendingRequests === 0 && DecisionsPending === 0 && !EventRequestPending) { BlurredWhilePending = false; }
				return;
			}
			Module["ueWebLockRefused"] = 1;
			if (Canvas) { Canvas.classList.add("ue-lock-refused"); }
			console.log("Wasm application: the browser refused pointer lock (" + Reason + "); the cursor shows until a click takes the lock, a focus loss before that pauses as a lost lock");
			// the focus went while the request was pending or this decision waited (Alt+Tab right after the click; it may be back
			// already): that blur found no refusal yet. A document that was already unfocused is no focus loss of the request's
			var Blurred = BlurredWhilePending;
			BlurredWhilePending = false;
			if (Blurred) {
				Module["ueWebLockRefused"] = 2;
				Atomics.add(HEAP32, LostAddress >>> 2, 1);
			}
		}, 0);
	};
	if (Canvas && Canvas.requestPointerLock) {
		var Request = Canvas.requestPointerLock;
		Canvas.requestPointerLock = function() {
			var Result = Request.apply(Canvas, arguments);
			if (!(Result && typeof Result.then === "function")) {
				if (PendingRequests === 0 && DecisionsPending === 0 && !EventRequestPending) { BlurredWhilePending = false; }
				EventRequestPending = true;
			}
			else {
				if (PendingRequests === 0 && DecisionsPending === 0 && !EventRequestPending) { BlurredWhilePending = false; }
				PendingRequests++;
				// a lock taken ends the refused state at once, before a focus loss could count it as well as the lock's own end
				Result.then(function() { PendingRequests--; Module["ueWebLockRefusedEnd"](); }, function(Reason) { PendingRequests--; Refused(Reason && Reason.name ? Reason.name : "rejected"); });
			}
			return Result;
		};
	}
	document.addEventListener("pointerlockerror", function() { EventRequestPending = false; Refused("pointerlockerror"); });
	window.addEventListener("blur", function() {
		if ((PendingRequests > 0 || DecisionsPending > 0 || EventRequestPending) && !Module["ueWebLockRefused"]) { BlurredWhilePending = true; }
		if (Module["ueWebLockRefused"] === 1 && Module["ueWebPageWanted"] && !document.pointerLockElement) {
			Module["ueWebLockRefused"] = 2;
			Atomics.add(HEAP32, LostAddress >>> 2, 1);
		}
	});
	document.addEventListener("pointerlockchange", function() {
		EventRequestPending = false;
		// a lock taken again (the game captured before its own exit's change came, or the browser merged them) ends that exit
		if (document.pointerLockElement) { Module["ueWebExitingLock"] = false; Module["ueWebLockRefusedEnd"](); return; }
		var GameEndedIt = !!Module["ueWebExitingLock"];
		Module["ueWebExitingLock"] = false;
		// a focus loss already counted for a refused lock (state 2) is this same exit: one Escape, not two
		var CountedByBlur = Module["ueWebLockRefused"] === 2;
		// the refused state ends with this exit, but a blur kept for a newer request still pending stays for its decision
		Module["ueWebLockRefused"] = 0;
		if (Canvas) { Canvas.classList.remove("ue-lock-refused"); }
		if (!GameEndedIt && !CountedByBlur && Module["ueWebPageWanted"]) { Atomics.add(HEAP32, LostAddress >>> 2, 1); }
	});
});

/**
 * Main thread: the canvas keeps its touches. Touch callbacks proxied to the game thread cannot cancel the browser's own
 * handling, so without this a tap is also sent as mouse events after the touch ones (touch-action only stops scrolling and zooming).
 */
EM_JS(void, WasmApplication_HoldCanvasTouches, (), {
	var Canvas = (typeof Module !== "undefined" && Module["canvas"]) ? Module["canvas"] : null;
	if (!Canvas) { return; }
	var Hold = function(E) { if (E.cancelable) { E.preventDefault(); } };
	["touchstart", "touchmove", "touchend", "touchcancel"].forEach(function(Type) { Canvas.addEventListener(Type, Hold, { passive: false }); });
});

namespace
{
	FWasmApplication* GApplication = nullptr;
	/** Canvas pixels per CSS pixel, for the page's life: the canvas size and the event coordinates both use it */
	double GCanvasScale = 1.0;

	/** The single printable character of a DOM KeyboardEvent.key ("a", "A", "1", " "), or 0 for named keys ("Enter") */
	uint32 PrintableCharacter(const char* Key)
	{
		const uint8* Bytes = reinterpret_cast<const uint8*>(Key);
		uint32 CodePoint = 0;
		int32 Length = 0;
		if (Bytes[0] < 0x80) { CodePoint = Bytes[0]; Length = 1; }
		else if ((Bytes[0] & 0xE0) == 0xC0) { CodePoint = Bytes[0] & 0x1F; Length = 2; }
		else if ((Bytes[0] & 0xF0) == 0xE0) { CodePoint = Bytes[0] & 0x0F; Length = 3; }
		else if ((Bytes[0] & 0xF8) == 0xF0) { CodePoint = Bytes[0] & 0x07; Length = 4; }
		for (int32 Index = 1; Index < Length; ++Index)
		{
			if ((Bytes[Index] & 0xC0) != 0x80) { return 0; }
			CodePoint = (CodePoint << 6) | (Bytes[Index] & 0x3F);
		}
		return (Length > 0 && Bytes[Length] == 0 && CodePoint >= 0x20 && CodePoint != 0x7F) ? CodePoint : 0;
	}

	/** DOM key codes do not tell left from right for Shift, Control and Alt: the event's location does (Windows' VK_L* codes) */
	int32 SidedKeyCode(const EmscriptenKeyboardEvent* Event)
	{
		const bool bRight = Event->location == DOM_KEY_LOCATION_RIGHT;
		switch (Event->keyCode)
		{
		case 16: return bRight ? 161 : 160;
		case 17: return bRight ? 163 : 162;
		case 18: return bRight ? 165 : 164;
		default: return int32(Event->keyCode);
		}
	}

	bool OnKey(int EventType, const EmscriptenKeyboardEvent* Event, void*)
	{
		if (!GApplication)
		{
			return false;
		}
		// WasmForge IME: suppress browser IME composition placeholder keys (keyCode 229 / "Process")
		// while CJK IME is composing; committed Unicode characters arrive via FWasmTextInputMethodSystem.
		if (Event->keyCode == 229 || FCStringAnsi::Strcmp(Event->key, "Process") == 0
			|| (EventType == EMSCRIPTEN_EVENT_KEYDOWN && FWasmTextInputMethodSystem::IsBrowserComposing()))
		{
			return false;
		}
		using EType = FWasmApplication::FEvent::EType;
		FWasmApplication::FEvent Out;
		Out.Type = EventType == EMSCRIPTEN_EVENT_KEYDOWN ? EType::KeyDown : EType::KeyUp;
		Out.Code = SidedKeyCode(Event);
		// Backspace has character 8 on key down and up, as MapVirtualKey gives it on native Windows, and a character event 8
		// (WM_CHAR there): Slate's text editing deletes on that character, and a focused text box keeps a plain Backspace key
		// down (no Ctrl or Alt in Slate's modifier state) on the promise of it. keyCode 229 is a key an IME is composing with
		// (key "Process", or "Backspace" in WebKit). Meta keeps character 0: Slate does not see Command on the web, so the
		// Delete command's Backspace chord still deletes a selection on key down
		const bool bBackspace = Event->keyCode == 8 && !Event->metaKey && FCStringAnsi::Strcmp(Event->key, "Backspace") == 0;
		Out.Character = bBackspace ? 8 : PrintableCharacter(Event->key);
		Out.bRepeat = Event->repeat != 0;
		// Clipboard shortcuts are numbered in the order the page's key listener numbers them (WasmClipboard.h), repeats too
		const UE::Wasm::Clipboard::EKey ClipboardKey = UE::Wasm::Clipboard::ClassifyKey(int32(Event->keyCode), Event->ctrlKey != 0, Event->shiftKey != 0, Event->altKey != 0);
		if (EventType == EMSCRIPTEN_EVENT_KEYDOWN && ClipboardKey != UE::Wasm::Clipboard::EKey::None && UE::Wasm::Clipboard::KeysNumbered())
		{
			static uint32 ClipboardKeys = 0;
			Out.ClipboardKey = uint8(ClipboardKey);
			Out.ClipboardSeq = ++ClipboardKeys;
		}
		GApplication->Pending.Add(Out);
		Out.ClipboardKey = 0;
		Out.ClipboardSeq = 0;
		// No character for Ctrl and Meta shortcuts. Backspace's character is decided in PumpMessages instead, from the modifier
		// state its key down is routed with
		if (EventType == EMSCRIPTEN_EVENT_KEYDOWN && Out.Character != 0 && (bBackspace || (!Event->ctrlKey && !Event->metaKey)))
		{
			Out.Type = EType::KeyChar;
			GApplication->Pending.Add(Out);
		}
		return true;
	}

	// UE 5.9: a mouse move's movementX/Y is measured from wherever the browser last saw the
	// pointer, so the first move after start-up, after the pointer enters the canvas and after a pointer-lock change carried
	// hundreds of pixels of mouse look (the Third Person camera started pitched fully up or down). Those moves keep their
	// position and drop their raw delta, as Windows resets its raw-input baseline. Callbacks all run on the game thread
	bool bResetRawMouseBaseline = true;

	/** Pointer locks the browser ended while the game wanted the mouse captured, counted on the main thread
	 *  (WasmApplication_WatchLockLoss) and answered with Escape in PumpMessages */
	std::atomic<int32> BrowserEndedLocks{0};
	static_assert(sizeof(std::atomic<int32>) == sizeof(int32) && std::atomic<int32>::is_always_lock_free, "read as a plain int by the page");

	/** Keys held when the window loses focus (Alt from Alt+Tab, a tab switch) get no key up from the browser */
	bool OnBlur(int, const EmscriptenFocusEvent*, void*)
	{
		if (GApplication)
		{
			FWasmApplication::FEvent Out;
			Out.Type = FWasmApplication::FEvent::EType::ReleaseKeys;
			GApplication->Pending.Add(Out);
		}
		return false;
	}

	bool OnMouseEnter(int, const EmscriptenMouseEvent*, void*)
	{
		bResetRawMouseBaseline = true;
		return false;
	}

	/** Whether the canvas holds pointer lock, from the browser's pointerlockchange events. They reach this thread in order with
	 *  the mouse events (both are proxied to it), so each mouse event carries the lock it was sent under (FEvent::bPointerLocked) */
	bool bCanvasPointerLocked = false;

	bool OnPointerLockChange(int, const EmscriptenPointerlockChangeEvent* Event, void*)
	{
		bCanvasPointerLocked = Event && Event->isActive && FCStringAnsi::Strcmp(Event->id, "canvas") == 0;
		bResetRawMouseBaseline = true;
		return false;
	}

	bool OnMouse(int EventType, const EmscriptenMouseEvent* Event, void*)
	{
		if (!GApplication)
		{
			return false;
		}
		using EType = FWasmApplication::FEvent::EType;
		FWasmApplication::FEvent Out;
		Out.Type = EventType == EMSCRIPTEN_EVENT_MOUSEDOWN ? EType::MouseDown : (EventType == EMSCRIPTEN_EVENT_MOUSEUP ? EType::MouseUp : EType::MouseMove);
		Out.Code = Event->button;
		Out.X = float(double(Event->targetX) * GCanvasScale);
		Out.Y = float(double(Event->targetY) * GCanvasScale);
		Out.DX = float(double(Event->movementX) * GCanvasScale);
		Out.DY = float(double(Event->movementY) * GCanvasScale);
		Out.bPointerLocked = bCanvasPointerLocked;
		if (Out.Type == EType::MouseMove && bResetRawMouseBaseline)
		{
			bResetRawMouseBaseline = false;
			Out.DX = 0.0f;
			Out.DY = 0.0f;
		}
		GApplication->Pending.Add(Out);
		return true;
	}

	bool OnWheel(int EventType, const EmscriptenWheelEvent* Event, void*)
	{
		if (!GApplication)
		{
			return false;
		}
		FWasmApplication::FEvent Out;
		Out.Type = FWasmApplication::FEvent::EType::Wheel;
		Out.X = float(double(Event->mouse.targetX) * GCanvasScale);
		Out.Y = float(double(Event->mouse.targetY) * GCanvasScale);
		// One notch: 100 pixels (DOM_DELTA_PIXEL in Chrome), 3 lines or one page; up is positive in UE
		const double Notches = Event->deltaMode == DOM_DELTA_PIXEL ? Event->deltaY / 100.0 : (Event->deltaMode == DOM_DELTA_LINE ? Event->deltaY / 3.0 : Event->deltaY);
		Out.DY = float(-Notches);
		GApplication->Pending.Add(Out);
		return true;
	}

	/** DOM touch identifiers (any integer) to UE touch indices 0-9 (ETouchIndex::Touch1-10), held until the touch ends */
	constexpr int32 MaxTouches = 10;
	int32 TouchIds[MaxTouches];
	bool bTouchIdsInitialized = false;

	int32 TouchIndex(int32 DomId, bool bAllocate)
	{
		if (!bTouchIdsInitialized)
		{
			bTouchIdsInitialized = true;
			for (int32& Id : TouchIds) { Id = INDEX_NONE; }
		}
		for (int32 Index = 0; Index < MaxTouches; ++Index)
		{
			if (TouchIds[Index] == DomId) { return Index; }
		}
		if (bAllocate)
		{
			for (int32 Index = 0; Index < MaxTouches; ++Index)
			{
				if (TouchIds[Index] == INDEX_NONE) { TouchIds[Index] = DomId; return Index; }
			}
		}
		return INDEX_NONE;
	}

	bool OnTouch(int EventType, const EmscriptenTouchEvent* Event, void*)
	{
		if (!GApplication)
		{
			return false;
		}
		using EType = FWasmApplication::FEvent::EType;
		const EType Type = EventType == EMSCRIPTEN_EVENT_TOUCHSTART ? EType::TouchStart : (EventType == EMSCRIPTEN_EVENT_TOUCHMOVE ? EType::TouchMove : EType::TouchEnd);
		for (int32 Index = 0; Index < Event->numTouches; ++Index)
		{
			const EmscriptenTouchPoint& Point = Event->touches[Index];
			if (!Point.isChanged)
			{
				continue;
			}
			const int32 UETouch = TouchIndex(Point.identifier, Type == EType::TouchStart);
			if (UETouch == INDEX_NONE)
			{
				continue;
			}
			if (Type == EType::TouchEnd)
			{
				TouchIds[UETouch] = INDEX_NONE;
			}
			FWasmApplication::FEvent Out;
			Out.Type = Type;
			Out.Code = UETouch;
			Out.X = float(double(Point.targetX) * GCanvasScale);
			Out.Y = float(double(Point.targetY) * GCanvasScale);
			GApplication->Pending.Add(Out);
		}
		// Handled: the browser does not scroll or zoom the page, or send the emulated mouse events
		return true;
	}

	bool OnResize(int, const EmscriptenUiEvent*, void*)
	{
		if (GApplication)
		{
			FWasmApplication::FEvent Out;
			Out.Type = FWasmApplication::FEvent::EType::Resize;
			GApplication->Pending.Add(Out);
		}
		return false;
	}

	EMouseButtons::Type MouseButton(int32 DomButton)
	{
		switch (DomButton)
		{
		case 0: return EMouseButtons::Left;
		case 1: return EMouseButtons::Middle;
		case 2: return EMouseButtons::Right;
		case 3: return EMouseButtons::Thumb01;
		case 4: return EMouseButtons::Thumb02;
		default: return EMouseButtons::Invalid;
		}
	}
}

void FWasmWindow::Initialize(const TSharedRef<FGenericWindowDefinition>& InDefinition, bool bShowImmediately)
{
	Definition = InDefinition;
	Width = FMath::Max(1, FMath::RoundToInt(InDefinition->WidthDesiredOnScreen));
	Height = FMath::Max(1, FMath::RoundToInt(InDefinition->HeightDesiredOnScreen));
	bIsVisible = bShowImmediately;
}

void FWasmWindow::ReshapeWindow(int32 X, int32 Y, int32 InWidth, int32 InHeight)
{
	Width = FMath::Max(1, InWidth);
	Height = FMath::Max(1, InHeight);
}

bool FWasmWindow::GetFullScreenInfo(int32& X, int32& Y, int32& OutWidth, int32& OutHeight) const
{
	X = 0;
	Y = 0;
	OutWidth = Width;
	OutHeight = Height;
	return true;
}

FWasmApplication::FWasmApplication()
	: GenericApplication(MakeShareable(new FWasmCursor()))
{
	GApplication = this;
	double Scales[2] = { 1.0, 1.0 };
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Out) { static_cast<double*>(Out)[0] = WasmApplication_CanvasScale(); static_cast<double*>(Out)[1] = WasmApplication_SceneScale(); }, Scales);
	const bool bPageScale = Scales[0] > 0.0;
	GCanvasScale = bPageScale ? Scales[0] : -Scales[0];
	UE_LOG(LogWasmInput, Display, TEXT("Wasm application: canvas scale %.3f, %s"), GCanvasScale,
		bPageScale ? TEXT("the page's (Module.canvasScale)") : TEXT("the canvas's size ratio (the page sets no Module.canvasScale)"));
	// A touch screen's canvas has the pixel density of a native phone build (wasm-loader.js ue-touch-dpr), so widgets laid out
	// in viewport pixels reach as far as natively; its 3D scene keeps the page's lower resolution through the secondary screen
	// percentage, as Android's DPI-based window does (AndroidWindow.cpp). A value the project or the command line set stays.
	// The mobile renderer applies no screen percentage without HDR (r.MobileHDR 0) or with the forward tier's tonemap
	// subpass: there the 3D scene renders at the full canvas, as on a native phone with those settings, and the log says so
	if (Scales[1] < 1.0)
	{
		IConsoleVariable* SecondaryScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SecondaryScreenPercentage.GameViewport"));
		const bool bApply = SecondaryScreenPercentage && (SecondaryScreenPercentage->GetFlags() & ECVF_SetByMask) == ECVF_SetByConstructor;
		if (bApply)
		{
			SecondaryScreenPercentage->Set(float(Scales[1] * 100.0), ECVF_SetByDeviceProfile);
		}
		const IConsoleVariable* MobileHDR = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MobileHDR"));
		const IConsoleVariable* TonemapSubpass = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Mobile.TonemapSubpass"));
		const bool bNoScreenPercentage = (MobileHDR && MobileHDR->GetInt() == 0) || (TonemapSubpass && TonemapSubpass->GetInt() == 1);
		UE_LOG(LogWasmInput, Display, TEXT("Wasm application: touch screen canvas, 3D scene at %.0f%% (r.SecondaryScreenPercentage.GameViewport %s)%s"),
			Scales[1] * 100.0, bApply ? TEXT("set") : TEXT("already set, kept"),
			bNoScreenPercentage ? TEXT("; with r.MobileHDR 0, or r.Mobile.TonemapSubpass 1 on the forward tier, the mobile renderer applies no screen percentage and the 3D scene renders at the full canvas") : TEXT(""));
	}
	// The calling thread (the game thread) receives the callbacks; the main thread proxies each event to it. The keydown
	// callback is registered on the main thread in one task with the clipboard's key listener (UE-411653), so both see the
	// same keys from the same first one and number the clipboard keys alike
	const pthread_t GameThread = EM_CALLBACK_THREAD_CONTEXT_CALLING_THREAD;
	struct FKeyDownRegistration { pthread_t Target; int32 Result; bool bClipboardKeys; } KeyDown{ pthread_self(), 0, false };
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void* Arg)
	{
		FKeyDownRegistration& R = *static_cast<FKeyDownRegistration*>(Arg);
		R.bClipboardKeys = UE::Wasm::Clipboard::InstallKeys();
		R.Result = emscripten_set_keydown_callback_on_thread(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey, R.Target);
	}, &KeyDown);
	UE_LOG(LogWasmInput, Display, TEXT("Wasm application: clipboard through the page's copy, cut and paste events; %s"),
		KeyDown.bClipboardKeys ? TEXT("paste keys wait for the page's answer with their text (Wasm.ClipboardPasteWaitMs)")
			: TEXT("the page does not answer paste keys (no window.uePage.clipboard): a paste reads the engine's own text"));
	const int32 Results[] = {
		KeyDown.Result,
		emscripten_set_keyup_callback_on_thread(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey, GameThread),
		emscripten_set_mousedown_callback_on_thread("#canvas", nullptr, true, OnMouse, GameThread),
		emscripten_set_mouseup_callback_on_thread(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnMouse, GameThread),
		emscripten_set_mousemove_callback_on_thread("#canvas", nullptr, true, OnMouse, GameThread),
		emscripten_set_wheel_callback_on_thread("#canvas", nullptr, true, OnWheel, GameThread),
		emscripten_set_mouseenter_callback_on_thread("#canvas", nullptr, true, OnMouseEnter, GameThread),
		emscripten_set_pointerlockchange_callback_on_thread(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, OnPointerLockChange, GameThread),
		emscripten_set_blur_callback_on_thread(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnBlur, GameThread),
		emscripten_set_touchstart_callback_on_thread("#canvas", nullptr, true, OnTouch, GameThread),
		emscripten_set_touchmove_callback_on_thread("#canvas", nullptr, true, OnTouch, GameThread),
		emscripten_set_touchend_callback_on_thread("#canvas", nullptr, true, OnTouch, GameThread),
		emscripten_set_touchcancel_callback_on_thread("#canvas", nullptr, true, OnTouch, GameThread),
		emscripten_set_resize_callback_on_thread(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnResize, GameThread) };
	UE_LOG(LogWasmInput, Display, TEXT("Wasm application: callback registration results %d %d %d %d %d %d %d %d %d, touch %d %d %d %d, resize %d (0 = success)"),
		Results[0], Results[1], Results[2], Results[3], Results[4], Results[5], Results[6], Results[7], Results[8], Results[9], Results[10], Results[11], Results[12], Results[13]);
	emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void*) { WasmApplication_HoldCanvasTouches(); }, nullptr);
	emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void*) { WasmApplication_WatchLockLoss(int(UPTRINT(&BrowserEndedLocks))); }, nullptr);
	TextInputMethodSystem = MakeUnique<FWasmTextInputMethodSystem>();
	TextInputMethodSystem->Initialize();
	UE_LOG(LogWasmInput, Display, TEXT("Wasm application: keyboard, mouse, IME and wheel callbacks on the game thread (canvas scale %.2f)"), GCanvasScale);
}

ITextInputMethodSystem* FWasmApplication::GetTextInputMethodSystem()
{
	return TextInputMethodSystem.Get();
}

/** Main thread: the canvas's CSS cursor */
EM_JS(void, WasmApplication_SetCanvasCursor, (const char* Css), {
	var Canvas = (typeof Module !== "undefined" && Module["canvas"]) || document.getElementById("canvas");
	// wasm64: the pointer can arrive as a BigInt (UTF8ToString asserts on one)
	if (Canvas) { Canvas.style.cursor = UTF8ToString(Number(Css)); }
});

/** Main thread: whether the device has a fine pointer (a mouse or trackpad); 1 where matchMedia is missing */
EM_JS(int, WasmApplication_HasFinePointer, (), {
	try { return (typeof matchMedia !== "function" || matchMedia("(any-pointer: fine)").matches) ? 1 : 0; } catch (e) { return 1; }
});

static const char* CssCursor(EMouseCursor::Type Type)
{
	switch (Type)
	{
	case EMouseCursor::None: return "none";
	// Slate sets Custom while it draws a software cursor widget (FSlateUser::ProcessCursorReply); with no custom shape the OS
	// cursor must not show beneath it
	case EMouseCursor::Custom: return "none";
	case EMouseCursor::TextEditBeam: return "text";
	case EMouseCursor::ResizeLeftRight: return "ew-resize";
	case EMouseCursor::ResizeUpDown: return "ns-resize";
	case EMouseCursor::ResizeSouthEast: return "nwse-resize";
	case EMouseCursor::ResizeSouthWest: return "nesw-resize";
	case EMouseCursor::CardinalCross: return "move";
	case EMouseCursor::Crosshairs:
	case EMouseCursor::EyeDropper: return "crosshair";
	case EMouseCursor::Hand: return "pointer";
	case EMouseCursor::GrabHand: return "grab";
	case EMouseCursor::GrabHandClosed: return "grabbing";
	case EMouseCursor::SlashedCircle: return "not-allowed";
	default: return "default";
	}
}

void FWasmCursor::Apply()
{
	const char* Css = bShown ? CssCursor(Type) : "none";
	if (Css == AppliedCss)
	{
		return;
	}
	AppliedCss = Css;
	// the literals live for the program's life, so the main thread can read the pointer whenever it runs the call
	emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg) { WasmApplication_SetCanvasCursor(static_cast<const char*>(Arg)); }, const_cast<char*>(Css));
}

bool FWasmApplication::IsMouseAttached() const
{
	// read once: a synchronous call to the main thread (the device's pointers don't change while the page runs, and a
	// mouse plugged in later shows up as bMouseSeen)
	static const bool bFinePointer = emscripten_is_main_runtime_thread()
		? WasmApplication_HasFinePointer() != 0
		: emscripten_sync_run_in_main_runtime_thread(EM_FUNC_SIG_I, WasmApplication_HasFinePointer) != 0;
	return bFinePointer || bMouseSeen;
}

void FWasmApplication::SetHighPrecisionMouseMode(const bool Enable, const TSharedPtr<FGenericWindow>& InWindow)
{
	if (Enable == bHighPrecisionMouse)
	{
		return;
	}
	bHighPrecisionMouse = Enable;
	UE_LOG(LogWasmInput, Display, TEXT("Wasm application: mouse capture %s"), Enable ? TEXT("on (pointer lock)") : TEXT("off (cursor)"));
	// The cursor stood still while the mouse was captured (PumpMessages): it goes back to where the pointer is on the page
	// (where the lock was taken, where a pointer that was never locked last was), through a move with no movement on the next
	// pump, so a menu's cursor starts under the pointer. Slate is no longer captured then, so the jump turns nothing
	// The move takes FreePointerPosition when it is handled (bCursorRestore), so a newer free move before it wins
	if (!Enable && bFreePointerSeen)
	{
		FEvent Move;
		Move.Type = FEvent::EType::MouseMove;
		Move.bCursorRestore = true;
		Pending.Add(Move);
	}
	// Async: the main thread runs it within the input event's user activation, which requestPointerLock needs
	emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg) { WasmApplication_SetPointerCapture(int(UPTRINT(Arg))); }, reinterpret_cast<void*>(UPTRINT(Enable ? 1 : 0)));
}

TSharedRef<FGenericWindow> FWasmApplication::MakeWindow()
{
	return MakeShareable(new FWasmWindow());
}

void FWasmApplication::InitializeWindow(const TSharedRef<FGenericWindow>& InWindow, const TSharedRef<FGenericWindowDefinition>& InDefinition,
	const TSharedPtr<FGenericWindow>& InParent, const bool bShowImmediately)
{
	const TSharedRef<FWasmWindow> Window = StaticCastSharedRef<FWasmWindow>(InWindow);
	Window->Initialize(InDefinition, bShowImmediately);
	// The application keeps no list of windows: each one lives as long as its SWindow holds it, so a destroyed one (a closed
	// menu or tooltip) goes away with its SWindow
	// The canvas's window is remembered: the first Normal, regular window, until it is destroyed (then the next one, a game
	// window made again). It gets one size check on the next pump: a turn of the phone before the resize callback was
	// registered (its event had no listener) or before this window existed left the canvas and the window at the page's first
	// size (UE-411884). HandleResize does nothing when the canvas's window already has the canvas's size
	if (!GetCanvasWindow().IsValid() && IsCanvasWindowDefinition(*InDefinition))
	{
		CanvasWindow = Window;
		FEvent Check;
		Check.Type = FEvent::EType::Resize;
		Pending.Add(Check);
	}
}

bool FWasmApplication::IsCanvasWindowDefinition(const FGenericWindowDefinition& Definition)
{
	return Definition.Type == EWindowType::Normal && Definition.IsRegularWindow;
}

TSharedPtr<FGenericWindow> FWasmApplication::GetCanvasWindow() const
{
	const TSharedPtr<FWasmWindow> Window = CanvasWindow.Pin();
	return (Window.IsValid() && !Window->bDestroyed) ? TSharedPtr<FGenericWindow>(Window) : TSharedPtr<FGenericWindow>();
}

FModifierKeysState FWasmApplication::GetModifierKeys() const
{
	return FModifierKeysState(KeysDown.Contains(160), KeysDown.Contains(161), KeysDown.Contains(162), KeysDown.Contains(163),
		KeysDown.Contains(164), KeysDown.Contains(165), false, false, false);
}

void FWasmApplication::PumpMessages(const float TimeDelta)
{
	// Runs the event callbacks the main thread proxied to this thread since the last pump
	emscripten_current_thread_process_queued_calls();
	// The browser ends pointer lock itself on Escape and does not pass that key press to the page, so the game never saw it:
	// hand it the Escape press it missed for each lock the browser ended while the game had the mouse captured. Other
	// browser-side releases (a tab switch, Alt+Tab) also blur the window, and a game that pauses on Escape pausing then is what
	// native does on focus loss. A focus loss while the browser refused the game's lock counts the same (no lock ended there)
	const int32 LostLocks = BrowserEndedLocks.exchange(0);
	if (LostLocks > 0 && CVarWasmEscapeOnPointerLockLoss.GetValueOnGameThread() != 0)
	{
		constexpr int32 EscapeKeyCode = 27;
		FEvent Out;
		Out.Code = EscapeKeyCode;
		Out.Character = 0;
		Out.bRepeat = false;
		Out.Type = FEvent::EType::KeyDown;
		Pending.Add(Out);
		Out.Type = FEvent::EType::KeyUp;
		Pending.Add(Out);
	}
	static bool bFirstPump = true;
	if (bFirstPump)
	{
		bFirstPump = false;
		UE_LOG(LogWasmInput, Display, TEXT("Wasm application: first message pump"));
	}
	// Mirrors the in-process clipboard setting for the page listener, which reads it at each key (WasmClipboard.h); the keys below
	// read it again as they are handled, since an event before them can change it
	UE::Wasm::Clipboard::UseInProcessClipboard();
	// WasmForge: flush queued CJK IME compositions & mobile soft-keyboard commits on the GameThread
	if (TextInputMethodSystem.IsValid())
	{
		TextInputMethodSystem->TickGameThread(MessageHandler);
	}
	if (Pending.Num() == 0)
	{
		return;
	}
	TArray<FEvent> Events = MoveTemp(Pending);
	Pending.Reset();
	UE::Wasm::Clipboard::FState& Clipboard = UE::Wasm::Clipboard::Get();
	// The first events always (a boot log shows input arrived), every event with Wasm.InputLog 1
	static int32 Logged = 0;
	const bool bLogAll = CVarWasmInputLog.GetValueOnGameThread() != 0;
	// Mouse-down and touch-start events name no window: Slate finds the window under the pointer (GetWindowUnderCursor), and
	// the window handed to these only goes to SetCapture, which this application leaves as GenericApplication's no-op
	const TSharedPtr<FGenericWindow> NoWindow;
	for (int32 Index = 0; Index < Events.Num(); ++Index)
	{
		const FEvent& Event = Events[Index];
		// A key the page field took going down is the field's going up too, also when the field has closed since: Slate never
		// saw it go down
		const bool bPageFieldKeyUp = Event.Type == FEvent::EType::KeyUp && PageTextFieldKeysDown.Remove(Event.Code) > 0;
		if (bPageFieldKeyUp || IsPageTextFieldKey(Event))
		{
			// Not a key Slate saw go down before the field took the keyboard (its repeats come here): that key up is Slate's
			if (Event.Type == FEvent::EType::KeyDown && !KeysDown.Contains(Event.Code))
			{
				PageTextFieldKeysDown.Add(Event.Code);
			}
			// A paste key's slot is not left waiting: the page field took the paste itself
			if (Event.Type == FEvent::EType::KeyDown && Event.ClipboardKey == uint8(UE::Wasm::Clipboard::EKey::Paste))
			{
				UE::Wasm::Clipboard::EAnswer Answer;
				FString Text;
				Clipboard.ResolvePasteKey(Event.ClipboardSeq, 0.0, 0.0, Answer, Text);
			}
			if (bLogAll)
			{
				UE_LOG(LogWasmInput, Display, TEXT("Wasm input: key code %d char %u left to the page text field"), Event.Code, Event.Character);
			}
			continue;
		}
		switch (Event.Type)
		{
		case FEvent::EType::KeyDown:
			// Still held when the field closed and repeating: Slate's from here on, its key up too
			PageTextFieldKeysDown.Remove(Event.Code);
			// A paste key goes with its own text (UE-411653): it and every event after it wait, in order, until its slot resolves
			if (Event.ClipboardKey == uint8(UE::Wasm::Clipboard::EKey::Paste))
			{
				const double Now = FPlatformTime::Seconds();
				if (HeldPasteKey != Event.ClipboardSeq)
				{
					HeldPasteKey = Event.ClipboardSeq;
					HeldPasteSince = Now;
				}
				UE::Wasm::Clipboard::EAnswer Answer;
				FString Text;
				const double MaxWait = UE::Wasm::Clipboard::PasteWaitSeconds();
				if (!Clipboard.ResolvePasteKey(Event.ClipboardSeq, Now - HeldPasteSince, MaxWait, Answer, Text))
				{
					Pending.Insert(Events.GetData() + Index, Events.Num() - Index, 0);
					if (bLogAll)
					{
						UE_LOG(LogWasmInput, Display, TEXT("Wasm input: %d event(s) wait behind paste key %u for its text"), Events.Num() - Index, Event.ClipboardSeq);
					}
					return;
				}
				HeldPasteKey = 0;
				if (Answer != UE::Wasm::Clipboard::EAnswer::InProcess && UE::Wasm::Clipboard::UseInProcessClipboard())
				{
					// resolved before the in-process clipboard was turned on: the key reads the engine's text, as every paste then does
					Answer = UE::Wasm::Clipboard::EAnswer::InProcess;
					Text.Reset();
				}
				UE_LOG(LogWasmInput, Display, TEXT("Wasm clipboard: paste key %u goes with %s, %d characters, after %.0f ms"), Event.ClipboardSeq,
					UE::Wasm::Clipboard::AnswerName(Answer), Text.Len(), (Now - HeldPasteSince) * 1000.0);
				KeysDown.Add(Event.Code);
				if (Answer == UE::Wasm::Clipboard::EAnswer::InProcess)
				{
					MessageHandler->OnKeyDown(Event.Code, Event.Character, Event.bRepeat);
					break;
				}
				Clipboard.BeginPasteKey(Text);
				MessageHandler->OnKeyDown(Event.Code, Event.Character, Event.bRepeat);
				Clipboard.EndPasteKey();
				break;
			}
			KeysDown.Add(Event.Code);
			if (Event.ClipboardKey == uint8(UE::Wasm::Clipboard::EKey::Copy))
			{
				// What Slate copies for the key goes to the page once, with the key's number
				Clipboard.BeginCopyKey(Event.ClipboardSeq);
				MessageHandler->OnKeyDown(Event.Code, Event.Character, Event.bRepeat);
				Clipboard.EndCopyKey(UE::Wasm::Clipboard::UseInProcessClipboard());
				break;
			}
			MessageHandler->OnKeyDown(Event.Code, Event.Character, Event.bRepeat);
			break;
		case FEvent::EType::KeyUp:
			KeysDown.Remove(Event.Code);
			MessageHandler->OnKeyUp(Event.Code, Event.Character, false);
			break;
		case FEvent::EType::KeyChar:
			// Backspace's character follows its key down only when Slate routed that key down without Ctrl or Alt (KeysDown, the
			// state it just used): with them the key down was a command (word delete, undo), and native Windows sends no WM_CHAR
			// for Alt and one Slate ignores for Ctrl. KeysDown learns a modifier only from its key down, so one held while the
			// page took focus is missing: Backspace then deletes one character, as the plain Backspace Slate saw, where native
			// Windows (which resyncs its modifiers on activation) deletes a word or undoes. A dropped character is not handed to
			// Slate
			if (Event.Character == 8)
			{
				const FModifierKeysState Modifiers = GetModifierKeys();
				if (Modifiers.IsControlDown() || Modifiers.IsAltDown())
				{
					if (bLogAll)
					{
						UE_LOG(LogWasmInput, Display, TEXT("Wasm input: key char 8 dropped, code %d (Ctrl or Alt down in Slate's modifier state)"), Event.Code);
					}
					continue;
				}
			}
			MessageHandler->OnKeyChar(TCHAR(Event.Character), Event.bRepeat);
			break;
		// Mouse look (UE-415874). In high-precision mode (Slate captured the mouse: the game's mouse look) Slate takes only raw
		// movement, as natively: Windows registers raw input only in that mode and hands Slate no WM_MOUSEMOVE in it
		// (FWindowsApplication), so the cursor does not move. On the web the canvas's pointer lock is that capture, and the
		// browser's movementX/Y are raw movement only under it: without the lock (before the click that takes it, after Escape
		// ended it, while the browser refuses it) the pointer is free over the page, and its moves turn nothing. The cursor
		// stays put in that mode: a cursor that moved would reach the captured viewport as mouse look as well (Slate's
		// OnMouseMove delta from its last position, FSceneViewport's captured MouseDelta), and from (0,0) at start-up the
		// first move or click turned the camera by the pointer's distance from the canvas's corner. Where the pointer is
		// is kept (FreePointerPosition) for the cursor to take when the mode ends
		case FEvent::EType::MouseDown:
		case FEvent::EType::MouseUp:
		{
			bMouseSeen = true;
			if (!Event.bPointerLocked)
			{
				FreePointerPosition = FVector2D(Event.X, Event.Y);
				bFreePointerSeen = true;
			}
			if (!bHighPrecisionMouse)
			{
				Cursor->SetPosition(FMath::RoundToInt(Event.X), FMath::RoundToInt(Event.Y));
			}
			// Under the lock the pointer does not move, so a click is where the cursor stands; captured without the lock (the
			// browser refused it) the pointer is free and the click is where it is
			const FVector2D Position = (bHighPrecisionMouse && Event.bPointerLocked) ? Cursor->GetPosition() : FVector2D(Event.X, Event.Y);
			if (Event.Type == FEvent::EType::MouseDown)
			{
				MessageHandler->OnMouseDown(NoWindow, MouseButton(Event.Code), Position);
			}
			else
			{
				MessageHandler->OnMouseUp(MouseButton(Event.Code), Position);
			}
			break;
		}
		case FEvent::EType::MouseMove:
			if (Event.bCursorRestore)
			{
				if (!bHighPrecisionMouse)
				{
					Cursor->SetPosition(FMath::RoundToInt(FreePointerPosition.X), FMath::RoundToInt(FreePointerPosition.Y));
					MessageHandler->OnMouseMove();
				}
				break;
			}
			bMouseSeen = true;
			if (!Event.bPointerLocked)
			{
				FreePointerPosition = FVector2D(Event.X, Event.Y);
				bFreePointerSeen = true;
			}
			if (bHighPrecisionMouse)
			{
				if (Event.bPointerLocked && (Event.DX != 0.0f || Event.DY != 0.0f))
				{
					MessageHandler->OnRawMouseMove(FMath::RoundToInt(Event.DX), FMath::RoundToInt(Event.DY));
				}
			}
			else
			{
				Cursor->SetPosition(FMath::RoundToInt(Event.X), FMath::RoundToInt(Event.Y));
				MessageHandler->OnMouseMove();
			}
			break;
		case FEvent::EType::Wheel:
			bMouseSeen = true;
			MessageHandler->OnMouseWheel(Event.DY, FVector2D(Event.X, Event.Y));
			break;
		case FEvent::EType::TouchStart:
			MessageHandler->OnTouchStarted(NoWindow, FVector2D(Event.X, Event.Y), 1.0f, Event.Code, FPlatformMisc::GetPlatformUserForUserIndex(0), IPlatformInputDeviceMapper::Get().GetDefaultInputDevice());
			break;
		case FEvent::EType::TouchMove:
			MessageHandler->OnTouchMoved(FVector2D(Event.X, Event.Y), 1.0f, Event.Code, FPlatformMisc::GetPlatformUserForUserIndex(0), IPlatformInputDeviceMapper::Get().GetDefaultInputDevice());
			break;
		case FEvent::EType::TouchEnd:
			MessageHandler->OnTouchEnded(FVector2D(Event.X, Event.Y), Event.Code, FPlatformMisc::GetPlatformUserForUserIndex(0), IPlatformInputDeviceMapper::Get().GetDefaultInputDevice());
			break;
		case FEvent::EType::Resize:
			HandleResize(GetCanvasWindow());
			break;
		case FEvent::EType::ReleaseKeys:
		{
			const TSet<int32> Held = MoveTemp(KeysDown);
			KeysDown.Reset();
			PageTextFieldKeysDown.Reset();
			for (const int32 Code : Held)
			{
				MessageHandler->OnKeyUp(Code, 0, false);
			}
			break;
		}
		}
		if (bLogAll || Logged++ < 12)
		{
			static const TCHAR* Names[] = { TEXT("key down"), TEXT("key up"), TEXT("key char"), TEXT("mouse down"), TEXT("mouse up"), TEXT("mouse move"), TEXT("wheel"), TEXT("release keys"), TEXT("touch start"), TEXT("touch move"), TEXT("touch end"), TEXT("resize") };
			UE_LOG(LogWasmInput, Display, TEXT("Wasm input: %s code %d char %u at (%.0f, %.0f) delta (%.1f, %.1f)"),
				Names[int32(Event.Type)], Event.Code, Event.Character, Event.X, Event.Y, Event.DX, Event.DY);
		}
	}
}

bool FWasmApplication::IsPageTextFieldKey(const FEvent& Event) const
{
	if (PageTextField == EWasmPageTextField::None)
	{
		return false;
	}
	switch (Event.Type)
	{
	case FEvent::EType::KeyChar:
		return true;
	case FEvent::EType::KeyDown:
	case FEvent::EType::KeyUp:
	{
		constexpr int32 TabKeyCode = 9;
		constexpr int32 EnterKeyCode = 13;
		constexpr int32 EscapeKeyCode = 27;
		constexpr int32 FirstModifierKeyCode = 160;
		constexpr int32 LastModifierKeyCode = 165;
		const bool bModifier = Event.Code >= FirstModifierKeyCode && Event.Code <= LastModifierKeyCode;
		const bool bTextBoxKey = Event.Code == EscapeKeyCode || Event.Code == TabKeyCode
			|| (Event.Code == EnterKeyCode && PageTextField == EWasmPageTextField::SingleLine);
		if (bModifier || bTextBoxKey)
		{
			return false;
		}
		// A key Slate saw go down before the field took the keyboard still gets its key up
		return !(Event.Type == FEvent::EType::KeyUp && KeysDown.Contains(Event.Code));
	}
	default:
		return false;
	}
}

void FWasmApplication::HandleResize(const TSharedPtr<FGenericWindow>& Window)
{
	// No canvas window (none yet, or it was destroyed): the canvas stays as it is; the next canvas window's creation checks again
	if (!Window.IsValid())
	{
		UE_LOG(LogWasmInput, Display, TEXT("Wasm application: resize check skipped, no canvas window"));
		return;
	}
	int Packed = 0;
	const double Scale = GCanvasScale;
	struct FArgs { double Scale; int* Packed; } Args{ Scale, &Packed };
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void* Arg) { FArgs& A = *static_cast<FArgs*>(Arg); *A.Packed = WasmApplication_ResizeCanvas(A.Scale); }, &Args);
	const int32 Width = Packed & 0xFFFF;
	const int32 Height = (Packed >> 16) & 0xFFFF;
	if (Width <= 0 || Height <= 0)
	{
		return;
	}
	const TSharedPtr<FWasmWindow> WasmWindow = StaticCastSharedPtr<FWasmWindow>(Window);
	if (WasmWindow->Width == Width && WasmWindow->Height == Height)
	{
		return;
	}
	UE_LOG(LogWasmInput, Display, TEXT("Wasm application: canvas resized to %dx%d"), Width, Height);
	WasmWindow->ReshapeWindow(0, 0, Width, Height);
	FDisplayMetrics Metrics;
	FDisplayMetrics::RebuildDisplayMetrics(Metrics);
	BroadcastDisplayMetricsChanged(Metrics);
	MessageHandler->OnSizeChanged(Window.ToSharedRef(), Width, Height, false);
	MessageHandler->OnResizingWindow(Window.ToSharedRef());
}

void FWasmApplication::SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
{
	GenericApplication::SetMessageHandler(InMessageHandler);
	if (Gamepad.IsValid())
	{
		Gamepad->SetMessageHandler(InMessageHandler);
	}
	for (const TSharedPtr<IInputDevice>& Device : ExternalInputDevices)
	{
		Device->SetMessageHandler(InMessageHandler);
	}
}

void FWasmApplication::PollGameDeviceState(const float TimeDelta)
{
	if (!bHasLoadedInputPlugins)
	{
		bHasLoadedInputPlugins = true;
		Gamepad = MakeShared<FWasmGamepad>(MessageHandler);
		for (IInputDeviceModule* Module : IModularFeatures::Get().GetModularFeatureImplementations<IInputDeviceModule>(IInputDeviceModule::GetModularFeatureName()))
		{
			TSharedPtr<IInputDevice> Device = Module->CreateInputDevice(MessageHandler);
			if (Device.IsValid())
			{
				ExternalInputDevices.Add(MoveTemp(Device));
			}
		}
		UE_LOG(LogWasmInput, Display, TEXT("Wasm application: %d external input devices"), ExternalInputDevices.Num());
	}
	Gamepad->Tick(TimeDelta);
	Gamepad->SendControllerEvents();
	for (const TSharedPtr<IInputDevice>& Device : ExternalInputDevices)
	{
		Device->Tick(TimeDelta);
		Device->SendControllerEvents();
	}
}

bool FWasmApplication::IsGamepadAttached() const
{
	if (Gamepad.IsValid() && Gamepad->IsGamepadAttached())
	{
		return true;
	}
	for (const TSharedPtr<IInputDevice>& Device : ExternalInputDevices)
	{
		if (Device->IsGamepadAttached())
		{
			return true;
		}
	}
	return false;
}
