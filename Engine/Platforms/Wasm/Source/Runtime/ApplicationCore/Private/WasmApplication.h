// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm application. One window, the page's canvas, which Slate draws into
// through an RHI viewport (the null application's windows render off screen, so nothing reached the canvas). Keyboard,
// mouse and wheel events arrive through Emscripten's Wasm callbacks, registered on the game thread so the browser main
// thread proxies each event to it; PumpMessages runs the queued callbacks and hands the events to Slate. Gamepads come from
// the browser's Gamepad API (WasmGamepad.h) and from IInputDeviceModule features, polled as on Linux.

#pragma once

#include "Containers/Map.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "GenericPlatform/GenericWindowDefinition.h"
#include "GenericPlatform/ICursor.h"
#include "WasmPlatformApplicationMisc.h"

class FWasmTextInputMethodSystem;

class FWasmWindow : public FGenericWindow, public TSharedFromThis<FWasmWindow>
{
public:
	virtual ~FWasmWindow() override;

	void Initialize(const TSharedRef<FGenericWindowDefinition>& InDefinition, bool bShowImmediately);
	void Initialize(uint32 InWindowId, bool bInIsPopupWindow, const TSharedRef<FGenericWindowDefinition>& InDefinition, bool bShowImmediately);
	void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InHandler) { MessageHandler = InHandler; }

	uint32 GetWindowId() const { return WindowId; }
	const FString& GetCanvasSelector() const { return CanvasSelector; }
	bool IsPopupWindow() const { return bIsPopupWindow; }
	FIntPoint GetScreenOrigin() const { return FIntPoint(PosX, PosY); }
	void UpdatePopupMetrics(int32 InLeft, int32 InTop, double InCssWidth, double InCssHeight, float InDpr, bool bNotifySlate);
	void SetPopupFocused(bool bInFocused) { bIsFocused = bInFocused; }

	virtual void ReshapeWindow(int32 X, int32 Y, int32 InWidth, int32 InHeight) override;
	virtual void MoveWindowTo(int32 X, int32 Y) override;
	/** Marks the window destroyed and releases any secondary popup and WebGPU selector registration */
	virtual void Destroy() override;
	virtual bool GetFullScreenInfo(int32& X, int32& Y, int32& Width, int32& Height) const override;
	virtual bool GetRestoredDimensions(int32& X, int32& Y, int32& OutWidth, int32& OutHeight) override { return GetFullScreenInfo(X, Y, OutWidth, OutHeight); }
	virtual void Show() override;
	virtual void Hide() override;
	virtual void SetWindowFocus() override;
	virtual void SetText(const TCHAR* const Text) override;
	virtual bool IsVisible() const override { return bIsVisible; }
	virtual void SetWindowMode(EWindowMode::Type InNewWindowMode) override { WindowMode = InNewWindowMode; }
	virtual EWindowMode::Type GetWindowMode() const override { return WindowMode; }
	virtual bool IsPointInWindow(int32 X, int32 Y) const override { return X >= 0 && Y >= 0 && X < Width && Y < Height; }
	/** The RHI maps this window handle to its canvas selector (#canvas or #ue-win-<id>) */
	virtual void* GetOSWindowHandle() const override { return const_cast<FWasmWindow*>(this); }
	virtual bool IsForegroundWindow() const override { return bIsVisible && (!bIsPopupWindow || bIsFocused); }
	virtual bool IsFullscreenSupported() const override { return !bIsPopupWindow; }
	virtual bool IsRenderingOffScreen() const override { return false; }
	virtual float GetDPIScaleFactor() const override { return DPIScaleFactor; }

	int32 Width = 0;
	int32 Height = 0;
	bool bDestroyed = false;

private:
	void EnsurePopupOpened();
	void RegisterSelector();
	void UnregisterSelector();

	TSharedPtr<FGenericApplicationMessageHandler> MessageHandler;
	uint32 WindowId = 0;
	FString CanvasSelector = TEXT("#canvas");
	bool bIsPopupWindow = false;
	bool bPopupOpened = false;
	bool bSelectorRegistered = false;
	bool bIsVisible = false;
	bool bIsFocused = true;
	int32 PosX = 0;
	int32 PosY = 0;
	float DPIScaleFactor = 1.0f;
	EWindowMode::Type WindowMode = EWindowMode::Windowed;
};

class FWasmCursor : public ICursor
{
public:
	virtual FVector2D GetPosition() const override { return Position; }
	virtual void SetPosition(const int32 X, const int32 Y) override { Position = FVector2D(X, Y); }
	/** The canvas's CSS cursor follows the type: none for EMouseCursor::None (Slate hides it, or the game draws a software one) */
	virtual void SetType(const EMouseCursor::Type InNewCursor) override { Type = InNewCursor; Apply(); }
	virtual EMouseCursor::Type GetType() const override { return Type; }
	virtual void GetSize(int32& Width, int32& Height) const override { Width = 16; Height = 16; }
	virtual void Show(bool bShow) override { bShown = bShow; Apply(); }
	virtual void Lock(const RECT* const Bounds) override {}
	virtual void SetTypeShape(EMouseCursor::Type InCursorType, void* CursorHandle) override {}
	void SetTargetWindowId(uint32 InWindowId);

private:
	/** Sets the target window canvas's CSS cursor on the browser main thread when it changes */
	void Apply();

	FVector2D Position = FVector2D::ZeroVector;
	EMouseCursor::Type Type = EMouseCursor::Default;
	bool bShown = true;
	uint32 TargetWindowId = 0;
	const char* AppliedCss = nullptr;
	uint32 AppliedWindowId = MAX_uint32;
};

class FWasmApplication : public GenericApplication
{
public:
	FWasmApplication();
	virtual ~FWasmApplication() override;

	virtual TSharedRef<FGenericWindow> MakeWindow() override;
	virtual void InitializeWindow(const TSharedRef<FGenericWindow>& Window, const TSharedRef<FGenericWindowDefinition>& InDefinition,
		const TSharedPtr<FGenericWindow>& InParent, const bool bShowImmediately) override;
	virtual void PumpMessages(const float TimeDelta) override;
	virtual bool IsCursorDirectlyOverSlateWindow() const override { return true; }
	/** A device with a fine pointer (matchMedia any-pointer: fine), or one a mouse event has come from: a phone or tablet
	 *  without a mouse reports none, so games that draw a mouse cursor (Lyra's software cursor) leave it off there */
	virtual bool IsMouseAttached() const override;
	/** Pointer lock follows Slate: on for high-precision (captured, hidden-cursor) input, off when a cursor is shown. In
	 *  high-precision mode Slate gets only raw movement, and only while the canvas holds pointer lock (see PumpMessages) */
	virtual void SetHighPrecisionMouseMode(const bool Enable, const TSharedPtr<FGenericWindow>& InWindow) override;
	virtual bool IsUsingHighPrecisionMouseMode() const override { return bHighPrecisionMouse; }
	/** Returns the hovered secondary popup window when active, else nullptr so Slate hit-tests windows sharing #canvas */
	virtual TSharedPtr<FGenericWindow> GetWindowUnderCursor() override;
	virtual FModifierKeysState GetModifierKeys() const override;
	virtual EWindowTransparency GetWindowTransparencySupport() const override { return EWindowTransparency::None; }
	virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
	/** Creates the gamepad reader and the IInputDeviceModule devices on the first call (the game's modules have loaded by
	 *  then), then ticks them */
	virtual void PollGameDeviceState(const float TimeDelta) override;
	virtual bool IsGamepadAttached() const override;
	virtual ITextInputMethodSystem* GetTextInputMethodSystem() override;
	virtual void DestroyApplication() override;

	/** Called by secondary FWasmWindow::Destroy() to clean up tracking maps and hover/focus state. */
	void OnWindowDestroyed(uint32 InWindowId);
	/** Called before opening an external browser modal (e.g. File System Access picker) to release pointer lock and held keys. */
	void NotifyExternalModalOpening();
	/** Looks up a tracked window by ID (0 = primary #canvas, >= 1 = popup #ue-win-<id>). */
	TSharedPtr<FWasmWindow> GetWindowById(uint32 InWindowId) const;

	/** An input event as the browser reported it (filled by the Wasm callbacks, on the game thread) */
	struct FEvent
	{
		/** ReleaseKeys: the window lost focus; every key still down gets its key up (the browser never sends those) */
		enum class EType : uint8 { KeyDown, KeyUp, KeyChar, MouseDown, MouseUp, MouseMove, Wheel, ReleaseKeys, TouchStart, TouchMove, TouchEnd, Resize };
		EType Type = EType::KeyDown;
		int32 Code = 0;       // keys: the DOM key code (sided for Shift, Control and Alt); mouse: the DOM button; touch: UE's touch index
		uint32 Character = 0; // KeyDown, KeyUp, KeyChar: the printable character, 8 for Backspace (0 with Meta or while an IME composes), or 0
		bool bRepeat = false;
		float X = 0.0f, Y = 0.0f;   // canvas pixels
		float DX = 0.0f, DY = 0.0f; // MouseMove: movement in canvas pixels; Wheel: DY in notches
		uint8 ClipboardKey = 0;     // KeyDown: UE::Wasm::Clipboard::EKey (a paste or copy shortcut), numbered ClipboardSeq
		uint32 ClipboardSeq = 0;
		bool bPointerLocked = false; // mouse events: the canvas held pointer lock when the browser sent the event
		bool bCursorRestore = false; // MouseMove: the one SetHighPrecisionMouseMode queues when capture ends (to FreePointerPosition)
	};
	/** The events of the next pump: the ones a paste key held (it first) and the ones that arrived since */
	TArray<FEvent> Pending;
	TSet<int32> KeysDown;
	/** FWasmPlatformApplicationMisc::SetPageTextField */
	EWasmPageTextField PageTextField = EWasmPageTextField::None;
	/** The keys whose key down the page text field took, until their key up */
	TSet<int32> PageTextFieldKeysDown;
	/** WasmForge: Browser CJK IME & mobile virtual keyboard system */
	TUniquePtr<FWasmTextInputMethodSystem> TextInputMethodSystem;

private:
	/** Whether a key event belongs to the page text field alone (PageTextField), so Slate does not get it */
	bool IsPageTextFieldKey(const FEvent& Event) const;
	/** The browser window resized (a rotation): sizes the canvas to its CSS size and tells Slate the window's new size */
	void HandleResize(const TSharedPtr<FGenericWindow>& Window);
	/** Drains forwarded mouse, wheel, keyboard, resize, focus, and close events from secondary popup windows. */
	void PumpSubWindowEvents();
	/** Whether a window of this definition can be the canvas's window: a Normal, regular window (no menu, tooltip, notification,
	 *  cursor decorator or other popup) */
	static bool IsCanvasWindowDefinition(const FGenericWindowDefinition& Definition);
	/** Whether a secondary window should spawn an independent same-origin popup window. */
	static bool IsSecondaryPopupDefinition(const FGenericWindowDefinition& Definition);
	/** The canvas's window (CanvasWindow while it is not destroyed), or none */
	TSharedPtr<FGenericWindow> GetCanvasWindow() const;
	/** The canvas's window: the first Normal, regular window this application made; a window made while it lives never
	 *  replaces it, and only after it is destroyed does the next such window take over (a game window made again) */
	TWeakPtr<FWasmWindow> CanvasWindow;
	/** Multi-window map: WindowId 0 -> primary #canvas, WindowId >= 1 -> secondary popup #ue-win-<id>. */
	TMap<uint32, TSharedPtr<FWasmWindow>> Windows;
	uint32 NextSubWindowId = 1;
	uint32 HoveredWindowId = 0;
	uint32 FocusedWindowId = 0;
	bool bDestroyed = false;

	TSharedPtr<class FWasmGamepad> Gamepad;
	TArray<TSharedPtr<class IInputDevice>> ExternalInputDevices;
	bool bHasLoadedInputPlugins = false;
	bool bHighPrecisionMouse = false;
	/** A mouse event has arrived (touches don't send them here: the canvas keeps its touches), so a mouse is attached */
	bool bMouseSeen = false;
	/** Where the last mouse event without pointer lock was (canvas pixels): the pointer's place on the page, which the cursor
	 *  takes again when high-precision mode ends (the cursor stays put while it is on) */
	FVector2D FreePointerPosition = FVector2D::ZeroVector;
	bool bFreePointerSeen = false;
	/** The paste key at the head of Pending that waits for its text, and since when (FPlatformTime::Seconds) */
	uint32 HeldPasteKey = 0;
	double HeldPasteSince = 0.0;
};
