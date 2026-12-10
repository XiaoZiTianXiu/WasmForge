// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmClipboard.h"
#include "WasmPlatformApplicationMisc.h"
#include "Containers/StringConv.h"
#include "HAL/IConsoleManager.h"
#include "Logging/LogMacros.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeLock.h"
#include <atomic>
#include <stdlib.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

DEFINE_LOG_CATEGORY_STATIC(LogWasmClipboard, Log, All);

static TAutoConsoleVariable<int32> CVarWasmClipboardPasteWaitMs(TEXT("Wasm.ClipboardPasteWaitMs"), 500,
	TEXT("How long a paste key (Ctrl+V, Shift+Insert) and the input after it wait, in order, for the page's answer with that ")
	TEXT("key's paste text (UE-411653). The page answers in the key's own task, so the wait is normally under a frame; a key ")
	TEXT("not answered in time pastes nothing"));

namespace
{
	std::atomic<bool> GKeysNumbered{false};
	/** The in-process clipboard setting, mirrored for the page listener (read with Atomics, so the size of an int) */
	std::atomic<int32> GInProcess{0};
	static_assert(sizeof(std::atomic<int32>) == sizeof(int32) && std::atomic<int32>::is_always_lock_free, "read as a plain int by the page");
	std::atomic<UE::Wasm::Clipboard::FState*> GAnswerTarget{nullptr};
}

/** Main thread: hands the engine's copy to the page ('ue-clipboard-copy' {seq, text}; text null for a copy key Slate copied
 *  nothing for). Address: a UTF-8 string, or 0 */
EM_JS(void, WasmClipboard_Announce, (int Seq, double Address), {
	var Text = Address ? UTF8ToString(Number(Address)) : null;
	if (typeof window !== "undefined" && window.dispatchEvent) {
		window.dispatchEvent(new CustomEvent("ue-clipboard-copy", { detail: { seq: Seq, text: Text } }));
	}
});

/**
 * Main thread, in the task that registers the engine's keydown callback (FWasmApplication), so this listener and that callback
 * see the same key events from the same first one: numbers the clipboard keys as OnKey does (UE::Wasm::Clipboard::ClassifyKey,
 * the same table) and hands each to the page ('ue-clipboard-key' {seq, kind: "paste"|"copy"}) inside the key's event. With the
 * in-process clipboard on, the page gets nothing and a paste key's slot is filled here ('in process'). Module.ueClipboardAnswer
 * (seq, text|null) is the page's answer for a paste key. Only for a page that answers (window.uePage.clipboard): 0 otherwise.
 */
EM_JS(int, WasmClipboard_InstallKeys, (int InProcessAddress), {
	if (typeof window === "undefined" || typeof Module === "undefined") { return 0; }
	var Page = window["uePage"];
	if (!(Page && Page["clipboard"])) { return 0; }
	var Kind = function(E) {
		var K = E.keyCode, C = !!E.ctrlKey, S = !!E.shiftKey, A = !!E.altKey;
		if ((K === 86 && C && !A) || (K === 45 && S && !C)) { return 1; }
		if (((K === 67 || K === 88) && C && !A) || (K === 45 && C && !S) || (K === 46 && S)) { return 2; }
		return 0;
	};
	var Answer = function(Seq, AnswerKind, Text) {
		_WasmClipboard_PageAnswer(Seq, AnswerKind, Text === null ? 0 : stringToNewUTF8(Text));
	};
	Module["ueClipboardKeyKind"] = Kind;
	Module["ueClipboardAnswer"] = function(Seq, Text) {
		Seq = Number(Seq);
		if (!(Seq > 0 && Seq <= 2147483647 && Math.floor(Seq) === Seq)) { return; }
		Answer(Seq, (Text === null || Text === undefined) ? 1 : 0, (Text === null || Text === undefined) ? null : String(Text));
	};
	var Seq = 0;
	window.addEventListener("keydown", function(E) {
		var K = Kind(E);
		if (!K) { return; }
		Seq++;
		if (Atomics.load(HEAP32, InProcessAddress >>> 2)) {
			if (K === 1) { Answer(Seq, 2, null); }
			return;
		}
		window.dispatchEvent(new CustomEvent("ue-clipboard-key", { detail: { seq: Seq, kind: K === 1 ? "paste" : "copy" } }));
	}, true);
	return 1;
});

/** Main thread (Module.ueClipboardAnswer, the page listener): an answer for paste key Seq; Address is a UTF-8 string this frees, or 0 */
extern "C" EMSCRIPTEN_KEEPALIVE void WasmClipboard_PageAnswer(int Seq, int Kind, double Address)
{
	char* Utf8 = reinterpret_cast<char*>(UPTRINT(Address));
	const FString Text = Utf8 ? FString(UTF8_TO_TCHAR(Utf8)) : FString();
	free(Utf8);
	using namespace UE::Wasm::Clipboard;
	if (Seq <= 0 || Kind < 0 || Kind > int(EAnswer::InProcess))
	{
		return;
	}
	FState* Target = GAnswerTarget.load();
	if (!(Target ? *Target : Get()).Answer(uint32(Seq), EAnswer(Kind), Text))
	{
		UE_LOG(LogWasmClipboard, Display, TEXT("Wasm clipboard: page answer for paste key %d dropped (that key is already resolved or answered)"), Seq);
	}
}

namespace UE::Wasm::Clipboard
{
	namespace
	{
		/** Any thread: 'ue-clipboard-copy' on the browser main thread, in order with the other announcements (the caller holds the lock) */
		void Announce(uint32 Seq, const TOptional<FString>& Text)
		{
			char* Utf8 = nullptr;
			if (Text.IsSet())
			{
				const FTCHARToUTF8 Converted(**Text);
				Utf8 = static_cast<char*>(malloc(Converted.Length() + 1));
				if (!Utf8)
				{
					return;
				}
				FMemory::Memcpy(Utf8, Converted.Get(), Converted.Length());
				Utf8[Converted.Length()] = 0;
			}
			if (emscripten_is_main_runtime_thread())
			{
				WasmClipboard_Announce(int(Seq), double(UPTRINT(Utf8)));
				free(Utf8);
				return;
			}
			struct FAnnouncement { uint32 Seq; char* Utf8; };
			FAnnouncement* Message = new FAnnouncement{ Seq, Utf8 };
			if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
				[](void* Arg) { FAnnouncement* M = static_cast<FAnnouncement*>(Arg); WasmClipboard_Announce(int(M->Seq), double(UPTRINT(M->Utf8))); free(M->Utf8); delete M; }, Message))
			{
				free(Utf8);
				delete Message;
			}
		}
	}

	EKey ClassifyKey(int32 K, bool C, bool S, bool A)
	{
		// Ctrl+V/C/X with or without Shift: the console's (UConsole::ProcessControlKey) take Shift too. Ctrl+Shift+Insert is
		// neither: Slate copies with it when it can and pastes otherwise, so its paste reads the engine's text
		if ((K == 86 && C && !A) || (K == 45 && S && !C))
		{
			return EKey::Paste;
		}
		if (((K == 67 || K == 88) && C && !A) || (K == 45 && C && !S) || (K == 46 && S))
		{
			return EKey::Copy;
		}
		return EKey::None;
	}

	const TCHAR* AnswerName(EAnswer Answer)
	{
		switch (Answer)
		{
		case EAnswer::Text: return TEXT("the page's text");
		case EAnswer::NoText: return TEXT("no text (no paste event)");
		case EAnswer::InProcess: return TEXT("in-process clipboard");
		case EAnswer::Timeout: return TEXT("no answer in time");
		case EAnswer::Dropped: return TEXT("its answer dropped (64 keys waiting)");
		default: return TEXT("overtaken by a later key's answer");
		}
	}

	bool FState::Answer(uint32 Seq, EAnswer Kind, const FString& InText)
	{
		FScopeLock ScopeLock(&Lock);
		if (Seq == 0 || Seq <= ResolvedThrough || Seq <= DroppedThrough || Slots.Contains(Seq))
		{
			return false;
		}
		if (Slots.Num() >= 64)
		{
			// the key this answer was for goes at once, with nothing, instead of waiting out its time
			DroppedThrough = FMath::Max(DroppedThrough, Seq);
			return false;
		}
		Slots.Add(Seq, FSlot{ Kind, InText });
		return true;
	}

	bool FState::ResolvePasteKey(uint32 Seq, double WaitedSeconds, double MaxWaitSeconds, EAnswer& OutAnswer, FString& OutText)
	{
		FScopeLock ScopeLock(&Lock);
		OutText.Reset();
		if (const FSlot* Slot = Slots.Find(Seq))
		{
			OutAnswer = Slot->Kind;
			OutText = Slot->Kind == EAnswer::Text ? Slot->Text : (Slot->Kind == EAnswer::InProcess ? Text : FString());
		}
		else
		{
			bool bLater = false;
			for (const TPair<uint32, FSlot>& Pair : Slots)
			{
				bLater |= Pair.Key > Seq;
			}
			const bool bDropped = Seq <= DroppedThrough;
			if (!bLater && !bDropped && WaitedSeconds < MaxWaitSeconds)
			{
				return false;
			}
			OutAnswer = bLater ? EAnswer::Overtaken : (bDropped ? EAnswer::Dropped : EAnswer::Timeout);
		}
		ResolvedThrough = FMath::Max(ResolvedThrough, Seq);
		for (auto It = Slots.CreateIterator(); It; ++It)
		{
			if (It.Key() <= ResolvedThrough)
			{
				It.RemoveCurrent();
			}
		}
		return true;
	}

	void FState::BeginPasteKey(const FString& InText)
	{
		FScopeLock ScopeLock(&Lock);
		KeyPaste = InText;
	}

	void FState::EndPasteKey()
	{
		FScopeLock ScopeLock(&Lock);
		KeyPaste.Reset();
	}

	void FState::BeginCopyKey(uint32 Seq)
	{
		FScopeLock ScopeLock(&Lock);
		CopyKey = Seq;
		CopyKeyText.Reset();
	}

	void FState::EndCopyKey(bool bInProcess)
	{
		FScopeLock ScopeLock(&Lock);
		// always announced, so the page settles what it started for the key (WebKit's ClipboardItem); never the text in process
		Announce(CopyKey, bInProcess ? TOptional<FString>() : CopyKeyText);
		CopyKey = 0;
		CopyKeyText.Reset();
	}

	void FState::Copy(const FString& InText, bool bInProcess)
	{
		FScopeLock ScopeLock(&Lock);
		Text = InText;
		if (CopyKey != 0 && IsInGameThread())
		{
			if (!bInProcess)
			{
				CopyKeyText = InText;
			}
		}
		else if (!bInProcess)
		{
			Announce(0, InText);
		}
	}

	FString FState::Paste()
	{
		FScopeLock ScopeLock(&Lock);
		return (KeyPaste.IsSet() && IsInGameThread()) ? *KeyPaste : Text;
	}

	FState& Get()
	{
		static FState State;
		return State;
	}

	bool InstallKeys()
	{
		check(emscripten_is_main_runtime_thread());
		UseInProcessClipboard();
		const bool bNumbered = WasmClipboard_InstallKeys(int(UPTRINT(&GInProcess))) != 0;
		GKeysNumbered.store(bNumbered);
		return bNumbered;
	}

	bool KeysNumbered()
	{
		return GKeysNumbered.load();
	}

	bool UseInProcessClipboard()
	{
		// Platform.UseInProcessClipboard is the engine's (ApplicationCore), found by name; -UseInProcessClipboard also turns it on
		static const bool bSwitch = FParse::Param(FCommandLine::Get(), TEXT("UseInProcessClipboard"));
		static std::atomic<IConsoleVariable*> Found{nullptr};
		IConsoleVariable* Variable = Found.load();
		if (!Variable)
		{
			Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("Platform.UseInProcessClipboard"));
			Found.store(Variable);
		}
		const bool bInProcess = bSwitch || (Variable && Variable->GetBool());
		GInProcess.store(bInProcess ? 1 : 0);
		return bInProcess;
	}

	double PasteWaitSeconds()
	{
		return FMath::Max(0, CVarWasmClipboardPasteWaitMs.GetValueOnAnyThread()) / 1000.0;
	}

	void SetAnswerTarget(FState* State)
	{
		GAnswerTarget.store(State);
	}
}

void FWasmPlatformApplicationMisc::ClipboardCopy(const TCHAR* Str)
{
	UE::Wasm::Clipboard::Get().Copy(FString(Str ? Str : TEXT("")), UE::Wasm::Clipboard::UseInProcessClipboard());
}

void FWasmPlatformApplicationMisc::ClipboardPaste(FString& Dest)
{
	Dest = UE::Wasm::Clipboard::Get().Paste();
}
