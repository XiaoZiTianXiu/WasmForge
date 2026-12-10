// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Application misc on Wasm. CreateApplication returns the canvas application
// (FWasmApplication); PumpMessages, which the engine loop calls once a frame, hands it the browser's input events.
// The clipboard is the engine's own text, which the page writes to and reads from the browser's clipboard in its copy, cut and
// paste events (Private/WasmClipboard.h; UE-411653).

#pragma once

#include "GenericPlatform/GenericPlatformApplicationMisc.h"

/** The page text field that has the keyboard for a Slate text box (FWasmPlatformTextField), if any */
enum class EWasmPageTextField : uint8
{
	None,
	SingleLine,
	MultiLine
};

struct FWasmPlatformApplicationMisc : public FGenericPlatformApplicationMisc
{
	static APPLICATIONCORE_API class GenericApplication* CreateApplication();
	static APPLICATIONCORE_API float GetDPIScaleFactorAtPoint(float X, float Y);
	static APPLICATIONCORE_API void PumpMessages(bool bFromMainLoop);
	/** A phone or a tablet (touch is the primary pointer) types with the browser's on-screen keyboard, which Slate's text
	 *  boxes ask for through FWasmPlatformTextField */
	static APPLICATIONCORE_API bool RequiresVirtualKeyboard();
	/** Game thread: says which page text field has the keyboard for a Slate text box. While one has it, the keys typed
	 *  into it edit that field, whose text becomes the text box's, so Slate gets only the keys the text box itself acts on:
	 *  Escape, Tab, the modifiers, and Enter for a single line. Slate editing with the other keys as well left the text
	 *  box with its own edit, made at its own caret (a Backspace on Android's keyboard is a real key) */
	static APPLICATIONCORE_API void SetPageTextField(EWasmPageTextField Field);
	/** Keeps the text as the engine's clipboard text; the page puts it on the browser's clipboard (not with the in-process clipboard) */
	static APPLICATIONCORE_API void ClipboardCopy(const TCHAR* Str);
	/** While Slate handles a paste key: that key's own text from the page's paste event (empty when there was none); otherwise
	 *  the engine's clipboard text */
	static APPLICATIONCORE_API void ClipboardPaste(FString& Dest);
};

typedef FWasmPlatformApplicationMisc FPlatformApplicationMisc;
