// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The web clipboard (UE-411653). The browser lets a page write the clipboard only in its copy and cut events (or inside a user
// activation) and read it only in its paste event, on the browser main thread; Slate copies and pastes synchronously on the game
// thread. So:
// - The engine's clipboard text is its own: ClipboardCopy sets it, and a paste that is not a paste key's reads it.
// - Clipboard keys, Slate's and the console's shortcuts (Ctrl+V and Shift+Insert paste; Ctrl+C, Ctrl+X, Ctrl+Insert and
//   Shift+Delete copy or cut; Ctrl+V/C/X with Shift too, as the console takes them), get a sequence number, counted from the same key events on both threads: on the browser main thread by a listener
//   installed in the same task as the engine's keydown callback (so neither sees a key the other does not), on the game thread
//   in that callback (FWasmApplication OnKey). The listener hands the number to the page ('ue-clipboard-key' {seq, kind}).
// - A paste key has its own text slot, which only the page's answer for its number fills (Module.ueClipboardAnswer(seq, text)).
//   FWasmApplication holds the key and every input event after it, in order, until the key resolves; Slate's paste on the key
//   then reads that slot's text. No answer within Wasm.ClipboardPasteWaitMs, an answer with no text or an empty one, and an
//   answer for a later key arriving first all paste nothing. An answer for a resolved or already answered number is dropped.
// - What Slate copies while handling a copy key goes to the page once, after the key, with the key's number ('ue-clipboard-copy'
//   {seq, text|null}): the page writes it inside the key's activation (WebKit: resolves that key's own ClipboardItem). Other
//   copies go with number 0.
// - The in-process clipboard (Platform.UseInProcessClipboard, -UseInProcessClipboard) keeps the page out: no copy reaches it, no
//   key is handed to it (the listener fills a paste key's slot with 'in process' itself) and every paste reads the engine's text.
// One lock guards the engine's text and the slots; nothing is fetched outside it.

#pragma once

#include "CoreTypes.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Misc/Optional.h"

namespace UE::Wasm::Clipboard
{
	/** A key's part in the clipboard: Slate's shortcuts (SlateEditableTextLayout.cpp, GenericCommands.cpp, exact chords for
	 *  Ctrl+C/V/X). Slate does not see Command on the web, so Meta does not count. The page listener has the same table */
	enum class EKey : uint8 { None, Paste, Copy };
	EKey ClassifyKey(int32 DomKeyCode, bool bCtrl, bool bShift, bool bAlt);

	/** How a paste key resolved. The first three are also the page listener's answer kinds (0, 1, 2) */
	enum class EAnswer : uint8 { Text, NoText, InProcess, Timeout, Overtaken, Dropped };
	const TCHAR* AnswerName(EAnswer Answer);

	/** The clipboard's state: the engine's text, the paste keys' slots and the copy key being handled, under one lock.
	 *  The engine uses one (Get()); System.Platform.Wasm.Clipboard makes its own */
	class FState
	{
	public:
		/** A page answer for paste key Seq (any thread). Dropped (false) when Seq is resolved, already answered, or 64 wait (then
		 *  the key and every earlier unanswered one resolve at once as Dropped, pasting nothing) */
		bool Answer(uint32 Seq, EAnswer Kind, const FString& Text);
		/** Game thread: resolves paste key Seq when its slot is filled, an answer for a later key is in (Overtaken), or it waited
		 *  MaxWaitSeconds (Timeout); false: it waits. OutText is what the key pastes */
		bool ResolvePasteKey(uint32 Seq, double WaitedSeconds, double MaxWaitSeconds, EAnswer& OutAnswer, FString& OutText);
		/** Game thread: Paste() on the game thread reads the key's text between these */
		void BeginPasteKey(const FString& Text);
		void EndPasteKey();
		/** Game thread: a Copy() on the game thread between these is announced after the key, once, with Seq (none, or the
		 *  in-process clipboard on at the copy or at EndCopyKey: null) */
		void BeginCopyKey(uint32 Seq);
		void EndCopyKey(bool bInProcess);
		/** ClipboardCopy: keeps the text; outside a copy key, announces it with number 0 unless bInProcess */
		void Copy(const FString& Text, bool bInProcess);
		/** ClipboardPaste: the paste key's text inside one, else the engine's */
		FString Paste();

	private:
		struct FSlot { EAnswer Kind; FString Text; };
		FCriticalSection Lock;
		FString Text;
		TMap<uint32, FSlot> Slots;
		uint32 ResolvedThrough = 0;
		uint32 DroppedThrough = 0;
		TOptional<FString> KeyPaste;
		uint32 CopyKey = 0;
		TOptional<FString> CopyKeyText;
	};
	FState& Get();

	/** Browser main thread, in the task that registers the engine's keydown callback: installs the key listener and
	 *  Module.ueClipboardAnswer when the page answers paste keys (window.uePage.clipboard); returns whether it does */
	bool InstallKeys();
	/** Whether clipboard keys are numbered (InstallKeys found a page that answers them) */
	bool KeysNumbered();
	/** Platform.UseInProcessClipboard (when the engine has it) or -UseInProcessClipboard; mirrored to the key listener */
	bool UseInProcessClipboard();
	/** Wasm.ClipboardPasteWaitMs in seconds */
	double PasteWaitSeconds();
	/** System.Platform.Wasm.Clipboard: the state the page's answers go to (null: Get()) */
	void SetAnswerTarget(FState* State);
}
