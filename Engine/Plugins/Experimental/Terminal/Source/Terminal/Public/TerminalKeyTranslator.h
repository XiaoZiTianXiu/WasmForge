// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FKeyEvent;

namespace UE::Terminal
{
	/** Options that influence key-to-byte translation. */
	struct FKeyTranslationOptions
	{
		/** DECCKM: when true, unmodified cursor / Home / End keys use SS3 sequences (ESC O x) instead of CSI (ESC [ x). */
		bool bApplicationCursorKeys = false;

		/** When true, Shift+Enter and Escape use ConPTY Win32 input sequences. */
		bool bWin32InputMode = false;

		/** Kitty keyboard protocol progressive enhancement flags. */
		uint8 KittyKeyboardFlags = 0;
	};

	/**
	 * Translate a Slate key event to the byte sequence a VT-compatible shell expects.
	 *
	 * Covers:
	 *  - Ctrl+A..Z via the `ch & 0x1F` bitmask.
	 *  - Ctrl+Space / [ / \ / ] / / / ? control-byte mappings.
	 *  - Enter (plus Shift+Enter), Tab (plus Shift+Tab = CSI Z), Escape, BackSpace (plus Ctrl/Alt variants).
	 *  - Arrows, Home, End, Insert, Delete, PageUp, PageDown, F1..F12 with the xterm modifier parameter
	 *    `1 + (Shift?1:0) + (Alt?2:0) + (Ctrl?4:0)`.
	 *  - Alt+<printable> readline meta: `ESC <byte>`. Guarded against AltGr (LeftCtrl + RightAlt on Windows).
	 *
	 * Returns an empty array when the key has no terminal meaning: pure modifier presses (Shift/Ctrl/Alt alone),
	 * unmapped keys, and printable characters that belong to the OnKeyChar path.
	 *
	 * Non-goals: DECKPAM (application keypad), C1 8-bit control sequences.
	 * Add with concrete motivation.
	 */
	TERMINAL_API TArray<uint8> TranslateKeyToBytes(const FKeyEvent& KeyEvent, const FKeyTranslationOptions& Options);
}
