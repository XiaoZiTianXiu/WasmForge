// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// System.Platform.Wasm.Clipboard (UE-411653): the engine's clipboard text across threads, the copies that reach the page, and the
// paste keys' slots (WasmClipboard.h): each key reads only its own answer, an answer that is late, empty, missing or overtaken
// pastes nothing, and the in-process clipboard keeps the page out. Run in a browser build made with -WasmAutomationTests:
// Automation RunTests System.Platform.Wasm.Clipboard. Its slot cases use a state of their own (the page's answers go to it while
// the test runs), so the application's key numbering is untouched; its copies reach the page like any copy.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "WasmClipboard.h"
#include "WasmPlatformApplicationMisc.h"
#include <atomic>
#include <stdlib.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

/** Main thread: records the engine's 'ue-clipboard-copy' events as "seq:text" ("seq:null" for none) from now on, until Stop */
EM_JS(void, WasmClipboardTest_Listen, (int bOn), {
	if (window["ueClipboardTestListener"]) {
		window.removeEventListener("ue-clipboard-copy", window["ueClipboardTestListener"]);
		window["ueClipboardTestListener"] = null;
	}
	window["ueClipboardTestCopies"] = [];
	if (!bOn) { return; }
	window["ueClipboardTestListener"] = function(Event) {
		var D = Event.detail || {};
		window["ueClipboardTestCopies"].push(String(D.seq) + ":" + (D.text === null ? "null" : String(D.text)));
	};
	window.addEventListener("ue-clipboard-copy", window["ueClipboardTestListener"]);
});

/** Main thread: the recorded copies joined with '|' as a new UTF-8 string (the caller frees it) */
EM_JS(double, WasmClipboardTest_Copies, (), {
	return stringToNewUTF8((window["ueClipboardTestCopies"] || []).join("|"));
});

/** Main thread: the page's answer for paste key Seq (Module.ueClipboardAnswer); bNull: no text. 0 when it is not installed */
EM_JS(int, WasmClipboardTest_PageAnswer, (int Seq, double TextAddress, int bNull), {
	if (typeof Module === "undefined" || typeof Module["ueClipboardAnswer"] !== "function") { return 0; }
	Module["ueClipboardAnswer"](Seq, bNull ? null : UTF8ToString(Number(TextAddress)));
	return 1;
});

/** Main thread: the page listener's key table on a key (Module.ueClipboardKeyKind): 0 none, 1 paste, 2 copy; -1 not installed */
EM_JS(int, WasmClipboardTest_ListenerKind, (int KeyCode, int Ctrl, int Shift, int Alt), {
	if (typeof Module === "undefined" || typeof Module["ueClipboardKeyKind"] !== "function") { return -1; }
	return Module["ueClipboardKeyKind"]({ keyCode: KeyCode, ctrlKey: !!Ctrl, shiftKey: !!Shift, altKey: !!Alt });
});

namespace
{
	using namespace UE::Wasm::Clipboard;

	template<typename FunctionType>
	void RunOnMainThread(FunctionType&& Function)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Function();
			return;
		}
		emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
			[](void* Data) { (*static_cast<std::remove_reference_t<FunctionType>*>(Data))(); }, &Function);
	}

	FString Copies()
	{
		double Address = 0.0;
		RunOnMainThread([&Address]() { Address = WasmClipboardTest_Copies(); });
		char* Utf8 = reinterpret_cast<char*>(UPTRINT(Address));
		const FString Text = Utf8 ? FString(UTF8_TO_TCHAR(Utf8)) : FString();
		free(Utf8);
		return Text;
	}

	/** The page answering paste key Seq through Module.ueClipboardAnswer, on the browser main thread */
	bool PageAnswer(uint32 Seq, const TCHAR* Text)
	{
		const FTCHARToUTF8 Utf8(Text ? Text : TEXT(""));
		const char* Data = Utf8.Get();
		int32 Result = 0;
		RunOnMainThread([&]() { Result = WasmClipboardTest_PageAnswer(int32(Seq), double(UPTRINT(Data)), Text ? 0 : 1); });
		return Result != 0;
	}

	/** What one paste key pastes: resolved at once (or after Waited), then Slate's read while handling it */
	struct FKeyResult { bool bResolved = false; EAnswer Answer = EAnswer::Timeout; FString Pasted; };
	FKeyResult PasteKey(FState& State, uint32 Seq, double Waited = 0.0, double MaxWait = 0.5)
	{
		FKeyResult Result;
		FString Text;
		Result.bResolved = State.ResolvePasteKey(Seq, Waited, MaxWait, Result.Answer, Text);
		if (Result.bResolved)
		{
			State.BeginPasteKey(Text);
			Result.Pasted = State.Paste();
			State.EndPasteKey();
		}
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWasmClipboardTest, "System.Platform.Wasm.Clipboard",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FWasmClipboardTest::RunTest(const FString& Parameters)
{
	FString Saved;
	FWasmPlatformApplicationMisc::ClipboardPaste(Saved);

	// 1. Copy then paste (not a paste key) gives the same text, characters outside the BMP (surrogate pairs) included
	const FString Text = TEXT("Web clipboard \U0001F642 ü 世界");
	FWasmPlatformApplicationMisc::ClipboardCopy(*Text);
	FString Pasted;
	FWasmPlatformApplicationMisc::ClipboardPaste(Pasted);
	TestEqual(TEXT("ClipboardPaste returns what ClipboardCopy kept"), Pasted, Text);

	// 2. Copies reach the page: outside a copy key with number 0; for a copy key once, after it, with its number and the last
	//    text Slate copied; a copy key Slate copied nothing for still settles with null
	RunOnMainThread([]() { WasmClipboardTest_Listen(1); });
	{
		FState State;
		State.Copy(TEXT("plain \U0001F44D"), false);
		State.BeginCopyKey(7);
		State.Copy(TEXT("first"), false);
		State.Copy(TEXT("cut text"), false);
		const FString DuringKey = Copies();
		State.EndCopyKey(false);
		State.BeginCopyKey(8);
		State.EndCopyKey(false);
		TestEqual(TEXT("nothing is announced while the copy key is handled"), DuringKey, FString(TEXT("0:plain \U0001F44D")));
		TestEqual(TEXT("the copy key's text goes once with its number; a key with no copy settles with null"), Copies(),
			FString(TEXT("0:plain \U0001F44D|7:cut text|8:null")));
	}

	// 3. One lock: a writer thread copies while this thread pastes, overlapping (each waits for the other to start); no torn text
	if (FPlatformProcess::SupportsMultithreading())
	{
		FState State;
		const FString A = TEXT("first text \U0001F600 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
		const FString B = TEXT("second \U0001F680");
		State.Copy(A, true);
		std::atomic<int32> Reads{0};
		std::atomic<int32> Writes{0};
		std::atomic<bool> bDone{false};
		TFuture<void> Writer = Async(EAsyncExecution::Thread, [&]()
		{
			while (!bDone.load())
			{
				State.Copy((Writes.load() % 2) ? A : B, true);
				++Writes;
			}
		});
		while (Writes.load() == 0) {}
		// reads go on until they have seen the text change 20 times, so they overlap the writes (5 s at most)
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		int32 Torn = 0;
		int32 Changes = 0;
		FString Last;
		while ((Reads.load() < 200 || Changes < 20) && FPlatformTime::Seconds() < Deadline)
		{
			const FString Read = State.Paste();
			Torn += (Read != A && Read != B) ? 1 : 0;
			Changes += (!Last.IsEmpty() && Read != Last) ? 1 : 0;
			Last = Read;
			++Reads;
		}
		bDone = true;
		Writer.Get();
		if (Changes < 20)
		{
			AddWarning(FString::Printf(TEXT("the pastes saw the text change only %d times: the writer and the reader barely overlapped"), Changes));
		}
		TestEqual(FString::Printf(TEXT("no torn text in %d pastes while another thread made %d copies"), Reads.load(), Writes.load()), Torn, 0);
	}

	// 4. The key table is the page listener's (the two number the same keys): Slate's paste, copy and cut shortcuts
	{
		struct FCase { int32 Code; bool C, S, A; EKey Kind; };
		const FCase Cases[] = {
			{ 86, true, false, false, EKey::Paste }, { 45, false, true, false, EKey::Paste }, { 45, false, true, true, EKey::Paste },
			{ 67, true, false, false, EKey::Copy }, { 88, true, false, false, EKey::Copy }, { 45, true, false, false, EKey::Copy },
			{ 88, true, true, false, EKey::Copy }, { 67, true, true, false, EKey::Copy }, { 46, false, true, false, EKey::Copy },
			{ 86, true, true, false, EKey::Paste }, { 45, true, true, false, EKey::None }, { 86, true, false, true, EKey::None }, { 86, false, false, false, EKey::None },
			{ 67, true, false, true, EKey::None }, { 45, false, false, false, EKey::None }, { 46, true, false, false, EKey::None }, { 66, true, false, false, EKey::None } };
		int32 Mismatches = 0, ListenerMissing = 0;
		for (const FCase& Case : Cases)
		{
			int32 Listener = 0;
			RunOnMainThread([&]() { Listener = WasmClipboardTest_ListenerKind(Case.Code, Case.C, Case.S, Case.A); });
			ListenerMissing += Listener < 0 ? 1 : 0;
			const EKey Engine = ClassifyKey(Case.Code, Case.C, Case.S, Case.A);
			if (Engine != Case.Kind || (Listener >= 0 && Listener != int32(Case.Kind)))
			{
				++Mismatches;
				AddError(FString::Printf(TEXT("key %d ctrl %d shift %d alt %d: engine %d, listener %d, Slate %d"), Case.Code, Case.C, Case.S, Case.A, int32(Engine), Listener, int32(Case.Kind)));
			}
		}
		TestEqual(TEXT("the engine and the page listener number Slate's clipboard shortcuts alike"), Mismatches, 0);
		TestEqual(TEXT("the page listener is installed (the template page answers paste keys)"), ListenerMissing, 0);
	}

	// 5-10. Paste keys, on a state of the test's own; the page's answers (Module.ueClipboardAnswer) go to it meanwhile
	FState State;
	SetAnswerTarget(&State);
	State.Copy(TEXT("old clipboard text"), false);
	{
		// 5. A paste key reads its own answer, through the page's Module.ueClipboardAnswer; the engine's text is unchanged after
		TestFalse(TEXT("before its answer a paste key waits"), PasteKey(State, 1).bResolved);
		TestTrue(TEXT("Module.ueClipboardAnswer is installed"), PageAnswer(1, TEXT("new text \U0001F389")));
		const FKeyResult One = PasteKey(State, 1);
		TestTrue(TEXT("after its answer it goes"), One.bResolved && One.Answer == EAnswer::Text);
		TestEqual(TEXT("Slate's paste on the key reads the key's text"), One.Pasted, FString(TEXT("new text \U0001F389")));
		TestEqual(TEXT("outside the key a paste reads the engine's text"), State.Paste(), FString(TEXT("old clipboard text")));

		// 6. Two paste keys answered before the pump: each reads its own text
		PageAnswer(2, TEXT("first paste"));
		PageAnswer(3, TEXT("second paste"));
		const FKeyResult Two = PasteKey(State, 2), Three = PasteKey(State, 3);
		TestEqual(TEXT("two keys in one pump: the first reads its own text"), Two.Pasted, FString(TEXT("first paste")));
		TestEqual(TEXT("two keys in one pump: the second reads its own text"), Three.Pasted, FString(TEXT("second paste")));

		// 7. A key not answered in time pastes nothing; its late answer is dropped and does not release the next key
		TestFalse(TEXT("an unanswered key waits within the cap"), PasteKey(State, 4, 0.4, 0.5).bResolved);
		const FKeyResult Four = PasteKey(State, 4, 0.5, 0.5);
		TestTrue(TEXT("at the cap it goes as a timeout"), Four.bResolved && Four.Answer == EAnswer::Timeout);
		TestEqual(TEXT("a timed-out key pastes nothing (not the previous clipboard)"), Four.Pasted, FString());
		TestFalse(TEXT("the timed-out key's late answer is dropped"), State.Answer(4, EAnswer::Text, TEXT("late")));
		TestFalse(TEXT("the next key still waits for its own answer"), PasteKey(State, 5).bResolved);
		State.Answer(5, EAnswer::Text, TEXT("fifth"));
		TestEqual(TEXT("and reads its own text when it comes"), PasteKey(State, 5).Pasted, FString(TEXT("fifth")));

		// 8. An empty answer and an answer with no text paste nothing, never the engine's previous text
		PageAnswer(6, TEXT(""));
		PageAnswer(7, nullptr);
		const FKeyResult Six = PasteKey(State, 6), Seven = PasteKey(State, 7);
		TestTrue(TEXT("an empty answer pastes nothing"), Six.bResolved && Six.Answer == EAnswer::Text && Six.Pasted.IsEmpty());
		TestTrue(TEXT("an answer with no text pastes nothing"), Seven.bResolved && Seven.Answer == EAnswer::NoText && Seven.Pasted.IsEmpty());

		// 9. An answer for a later key first: this key's answer was lost, it pastes nothing at once; the later key reads its own
		State.Answer(9, EAnswer::Text, TEXT("ninth"));
		const FKeyResult Eight = PasteKey(State, 8);
		TestTrue(TEXT("a key overtaken by a later key's answer goes at once, with nothing"), Eight.bResolved && Eight.Answer == EAnswer::Overtaken && Eight.Pasted.IsEmpty());
		TestFalse(TEXT("its own answer after that is dropped"), State.Answer(8, EAnswer::Text, TEXT("eighth")));
		TestEqual(TEXT("the later key reads its own text"), PasteKey(State, 9).Pasted, FString(TEXT("ninth")));
		TestFalse(TEXT("a second answer for a key is dropped"), State.Answer(10, EAnswer::Text, TEXT("a")) && State.Answer(10, EAnswer::Text, TEXT("b")));
		TestEqual(TEXT("the first answer stands"), PasteKey(State, 10).Pasted, FString(TEXT("a")));

		// 10. In process: a paste key's slot says so (the listener fills it) and reads the engine's text; copies reach no page
		State.Answer(11, EAnswer::InProcess, FString());
		TestEqual(TEXT("an in-process paste key reads the engine's text"), PasteKey(State, 11).Pasted, FString(TEXT("old clipboard text")));
		RunOnMainThread([]() { WasmClipboardTest_Listen(1); });
		State.Copy(TEXT("kept in process"), true);
		State.BeginCopyKey(12);
		State.Copy(TEXT("copy key in process"), true);
		State.EndCopyKey(true);
		// turned on while a copy key is handled: its copy reaches no page either
		State.BeginCopyKey(13);
		State.Copy(TEXT("copied before the setting"), false);
		State.EndCopyKey(true);
		TestEqual(TEXT("in process: no copy reaches the page, and a copy key settles with null"), Copies(), FString(TEXT("12:null|13:null")));
		TestEqual(TEXT("in process: the engine keeps the text"), State.Paste(), FString(TEXT("copy key in process")));
	}
	{
		// 10b. Past 64 waiting answers one is dropped: its key, and an unanswered one before it, go at once with nothing
		FState Full;
		for (uint32 Seq = 1; Seq <= 64; ++Seq)
		{
			Full.Answer(Seq, EAnswer::Text, TEXT("waiting"));
		}
		TestFalse(TEXT("a 65th waiting answer is dropped"), Full.Answer(66, EAnswer::Text, TEXT("dropped")));
		TestFalse(TEXT("a late answer for an earlier key is dropped too"), Full.Answer(65, EAnswer::Text, TEXT("late")));
		for (uint32 Seq = 1; Seq <= 64; ++Seq)
		{
			PasteKey(Full, Seq);
		}
		const FKeyResult Unanswered = PasteKey(Full, 65), Dropped = PasteKey(Full, 66);
		TestTrue(TEXT("an unanswered key before the dropped answer does not wait out its time"), Unanswered.bResolved && Unanswered.Answer == EAnswer::Dropped && Unanswered.Pasted.IsEmpty());
		TestTrue(TEXT("the key whose answer was dropped goes at once with nothing"), Dropped.bResolved && Dropped.Answer == EAnswer::Dropped && Dropped.Pasted.IsEmpty());
	}
	SetAnswerTarget(nullptr);
	// answers come on the main thread: one round trip there lets any answer that already read the test's state finish with it
	RunOnMainThread([]() {});

	// 11. The engine's setting: Platform.UseInProcessClipboard (when this engine has it) and the switch turn it on
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("Platform.UseInProcessClipboard")))
	{
		// set and restored at the priority it has, so a higher one (the console, a device profile) does not ignore the test's value
		const bool bWas = Variable->GetBool();
		const EConsoleVariableFlags Priority = EConsoleVariableFlags(Variable->GetFlags() & ECVF_SetByMask);
		Variable->Set(true, Priority);
		const bool bOn = UseInProcessClipboard();
		RunOnMainThread([]() { WasmClipboardTest_Listen(1); });
		FWasmPlatformApplicationMisc::ClipboardCopy(TEXT("in process only"));
		const FString Seen = Copies();
		Variable->Set(bWas, Priority);
		UseInProcessClipboard();
		TestTrue(TEXT("Platform.UseInProcessClipboard 1 turns the in-process clipboard on"), bOn);
		TestEqual(TEXT("with it, ClipboardCopy reaches no page"), Seen, FString());
	}
	else
	{
		AddInfo(TEXT("this engine has no Platform.UseInProcessClipboard; only -UseInProcessClipboard turns the in-process clipboard on"));
	}

	RunOnMainThread([]() { WasmClipboardTest_Listen(0); });
	FWasmPlatformApplicationMisc::ClipboardCopy(*Saved);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
