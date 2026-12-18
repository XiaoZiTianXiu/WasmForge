// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge CJK IME & Mobile Virtual Keyboard implementation for WebAssembly.

#include "WasmTextInputMethodSystem.h"

#include "Containers/StringConv.h"
#include "HAL/CriticalSection.h"
#include "Logging/LogMacros.h"
#include "Misc/ScopeLock.h"

#include <stdlib.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

DEFINE_LOG_CATEGORY_STATIC(LogWasmIme, Log, All);

namespace
{
	FCriticalSection GActiveImeLock;
	FWasmTextInputMethodSystem* GActiveImeSystem = nullptr;
	std::atomic<bool> GBrowserComposing{ false };

	class FWasmTextInputMethodChangeNotifier : public ITextInputMethodChangeNotifier
	{
	public:
		FWasmTextInputMethodChangeNotifier(FWasmTextInputMethodSystem* InOwner, const TSharedRef<ITextInputMethodContext>& InContext)
			: Owner(InOwner)
			, Context(InContext)
		{
		}

		virtual void NotifyLayoutChanged(const ELayoutChangeType ChangeType) override
		{
			if (Owner && ChangeType == ELayoutChangeType::Changed)
			{
				if (TSharedPtr<ITextInputMethodContext> Pinned = Context.Pin())
				{
					if (Owner->IsActiveContext(Pinned.ToSharedRef()))
					{
						Owner->SyncCaretBoundsToBrowser();
					}
				}
			}
		}

		virtual void NotifySelectionChanged() override
		{
			if (Owner)
			{
				if (TSharedPtr<ITextInputMethodContext> Pinned = Context.Pin())
				{
					if (Owner->IsActiveContext(Pinned.ToSharedRef()))
					{
						Owner->SyncCaretBoundsToBrowser();
					}
				}
			}
		}

		virtual void NotifyTextChanged(const uint32 BeginIndex, const uint32 OldLength, const uint32 NewLength) override
		{
			(void)BeginIndex;
			(void)OldLength;
			(void)NewLength;
		}

		virtual void CancelComposition() override
		{
			GBrowserComposing.store(false, std::memory_order_relaxed);
		}

	private:
		FWasmTextInputMethodSystem* Owner = nullptr;
		TWeakPtr<ITextInputMethodContext> Context;
	};

	template <typename TFunc>
	void RunImeOnBrowserMainThread(TFunc&& Func)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Func();
			return;
		}
		using FCallback = TUniqueFunction<void()>;
		FCallback* Box = new FCallback(Forward<TFunc>(Func));
		if (!emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Arg)
			{
				FCallback* Fn = static_cast<FCallback*>(Arg);
				(*Fn)();
				delete Fn;
			},
			Box))
		{
			delete Box;
		}
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmIME_OnCompositionStart()
{
	GBrowserComposing.store(true, std::memory_order_relaxed);
	FScopeLock Lock(&GActiveImeLock);
	if (GActiveImeSystem)
	{
		GActiveImeSystem->EnqueueCompositionStart();
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmIME_OnCompositionUpdate(double Utf8Address)
{
	char* Utf8 = reinterpret_cast<char*>(static_cast<UPTRINT>(Utf8Address));
	FString Text = Utf8 ? FString(UTF8_TO_TCHAR(Utf8)) : FString();
	if (Utf8) { free(Utf8); }

	GBrowserComposing.store(true, std::memory_order_relaxed);
	FScopeLock Lock(&GActiveImeLock);
	if (GActiveImeSystem)
	{
		GActiveImeSystem->EnqueueCompositionUpdate(MoveTemp(Text));
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmIME_OnCompositionEnd(double Utf8Address)
{
	char* Utf8 = reinterpret_cast<char*>(static_cast<UPTRINT>(Utf8Address));
	FString Text = Utf8 ? FString(UTF8_TO_TCHAR(Utf8)) : FString();
	if (Utf8) { free(Utf8); }

	GBrowserComposing.store(false, std::memory_order_relaxed);
	FScopeLock Lock(&GActiveImeLock);
	if (GActiveImeSystem)
	{
		GActiveImeSystem->EnqueueCompositionEnd(MoveTemp(Text));
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmIME_OnDirectTextInput(double Utf8Address)
{
	char* Utf8 = reinterpret_cast<char*>(static_cast<UPTRINT>(Utf8Address));
	FString Text = Utf8 ? FString(UTF8_TO_TCHAR(Utf8)) : FString();
	if (Utf8) { free(Utf8); }

	if (Text.IsEmpty())
	{
		return;
	}
	FScopeLock Lock(&GActiveImeLock);
	if (GActiveImeSystem)
	{
		GActiveImeSystem->EnqueueDirectTextCommit(MoveTemp(Text));
	}
}

EM_JS(void, WasmIME_InstallJS, (), {
	if (typeof window === "undefined") { return; }
	var Ime = window["ueIme"];
	if (!Ime || typeof Ime["_attach"] !== "function") { return; }
	Ime["_attach"]({
		"compositionStart": function() {
			_WasmIME_OnCompositionStart();
		},
		"compositionUpdate": function(text) {
			var ptr = stringToNewUTF8(String(text || ""));
			_WasmIME_OnCompositionUpdate(Number(ptr));
		},
		"compositionEnd": function(text) {
			var ptr = stringToNewUTF8(String(text || ""));
			_WasmIME_OnCompositionEnd(Number(ptr));
		},
		"directInput": function(text) {
			var ptr = stringToNewUTF8(String(text || ""));
			_WasmIME_OnDirectTextInput(Number(ptr));
		}
	});
});

EM_JS(void, WasmIME_SetActiveJS, (int bActive, double X, double Y, double W, double H), {
	if (typeof window === "undefined") { return; }
	var Ime = window["ueIme"];
	if (Ime && typeof Ime["_setActive"] === "function") {
		Ime["_setActive"](!!bActive, X, Y, W, H);
	}
});

EM_JS(void, WasmIME_UpdateCaretJS, (double X, double Y, double W, double H), {
	if (typeof window === "undefined") { return; }
	var Ime = window["ueIme"];
	if (Ime && typeof Ime["_setCaret"] === "function") {
		Ime["_setCaret"](X, Y, W, H);
	}
});

FWasmTextInputMethodSystem::FWasmTextInputMethodSystem()
{
	FScopeLock Lock(&GActiveImeLock);
	GActiveImeSystem = this;
}

FWasmTextInputMethodSystem::~FWasmTextInputMethodSystem()
{
	FScopeLock Lock(&GActiveImeLock);
	if (GActiveImeSystem == this)
	{
		GActiveImeSystem = nullptr;
	}
	GBrowserComposing.store(false, std::memory_order_relaxed);
}

void FWasmTextInputMethodSystem::Initialize()
{
	RunImeOnBrowserMainThread([]()
	{
		WasmIME_InstallJS();
	});
	UE_LOG(LogWasmIme, Display, TEXT("WasmForge IME: browser CJK IME & mobile keyboard bridge attached."));
}

bool FWasmTextInputMethodSystem::IsBrowserComposing()
{
	return GBrowserComposing.load(std::memory_order_relaxed);
}

void FWasmTextInputMethodSystem::EnqueueCompositionStart()
{
	PendingEvents.Enqueue(FImeEvent{ EImeEventKind::CompositionStart, FString() });
}

void FWasmTextInputMethodSystem::EnqueueCompositionUpdate(FString&& Text)
{
	PendingEvents.Enqueue(FImeEvent{ EImeEventKind::CompositionUpdate, MoveTemp(Text) });
}

void FWasmTextInputMethodSystem::EnqueueCompositionEnd(FString&& Text)
{
	PendingEvents.Enqueue(FImeEvent{ EImeEventKind::CompositionEnd, MoveTemp(Text) });
}

void FWasmTextInputMethodSystem::EnqueueDirectTextCommit(FString&& Text)
{
	PendingEvents.Enqueue(FImeEvent{ EImeEventKind::DirectCommit, MoveTemp(Text) });
}

void FWasmTextInputMethodSystem::ApplyDefaults(const TSharedRef<FGenericWindow>& InWindow)
{
	(void)InWindow;
}

TSharedPtr<ITextInputMethodChangeNotifier> FWasmTextInputMethodSystem::RegisterContext(const TSharedRef<ITextInputMethodContext>& Context)
{
	return MakeShareable(new FWasmTextInputMethodChangeNotifier(this, Context));
}

void FWasmTextInputMethodSystem::UnregisterContext(const TSharedRef<ITextInputMethodContext>& Context)
{
	if (IsActiveContext(Context))
	{
		DeactivateContext(Context);
	}
}

void FWasmTextInputMethodSystem::ActivateContext(const TSharedRef<ITextInputMethodContext>& Context)
{
	ActiveContext = Context;
	bIsComposingInContext = false;
	CompositionBeginIndex = 0;
	CompositionLength = 0;

	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Size = FVector2D(16.0, 24.0);
	uint32 SelBegin = 0, SelLen = 0;
	ITextInputMethodContext::ECaretPosition CaretPos = ITextInputMethodContext::ECaretPosition::Ending;
	Context->GetSelectionRange(SelBegin, SelLen, CaretPos);
	if (!Context->GetTextBounds(SelBegin, SelLen, Pos, Size))
	{
		Context->GetScreenBounds(Pos, Size);
	}
	const double X = Pos.X, Y = Pos.Y, W = Size.X, H = Size.Y;
	RunImeOnBrowserMainThread([X, Y, W, H]()
	{
		WasmIME_SetActiveJS(1, X, Y, W, H);
	});
}

void FWasmTextInputMethodSystem::DeactivateContext(const TSharedRef<ITextInputMethodContext>& Context)
{
	if (IsActiveContext(Context))
	{
		if (bIsComposingInContext && Context->IsComposing())
		{
			Context->EndComposition();
		}
		bIsComposingInContext = false;
		CompositionBeginIndex = 0;
		CompositionLength = 0;
		ActiveContext.Reset();
		GBrowserComposing.store(false, std::memory_order_relaxed);
		RunImeOnBrowserMainThread([]()
		{
			WasmIME_SetActiveJS(0, 0.0, 0.0, 0.0, 0.0);
		});
	}
}

bool FWasmTextInputMethodSystem::IsActiveContext(const TSharedRef<ITextInputMethodContext>& Context) const
{
	return ActiveContext.Pin() == Context;
}

bool FWasmTextInputMethodSystem::HasActiveContext() const
{
	return ActiveContext.IsValid();
}

void FWasmTextInputMethodSystem::SyncCaretBoundsToBrowser()
{
	TSharedPtr<ITextInputMethodContext> Context = ActiveContext.Pin();
	if (!Context.IsValid())
	{
		return;
	}
	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Size = FVector2D(16.0, 24.0);
	uint32 SelBegin = 0, SelLen = 0;
	ITextInputMethodContext::ECaretPosition CaretPos = ITextInputMethodContext::ECaretPosition::Ending;
	Context->GetSelectionRange(SelBegin, SelLen, CaretPos);
	if (!Context->GetTextBounds(SelBegin, SelLen, Pos, Size))
	{
		Context->GetScreenBounds(Pos, Size);
	}
	const double X = Pos.X, Y = Pos.Y, W = Size.X, H = Size.Y;
	RunImeOnBrowserMainThread([X, Y, W, H]()
	{
		WasmIME_UpdateCaretJS(X, Y, W, H);
	});
}

void FWasmTextInputMethodSystem::TickGameThread(const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler)
{
	FImeEvent Ev;
	while (PendingEvents.Dequeue(Ev))
	{
		TSharedPtr<ITextInputMethodContext> Context = ActiveContext.Pin();
		switch (Ev.Kind)
		{
		case EImeEventKind::CompositionStart:
			HandleCompositionStart(Context);
			break;
		case EImeEventKind::CompositionUpdate:
			HandleCompositionUpdate(Context, Ev.Text);
			break;
		case EImeEventKind::CompositionEnd:
			HandleCompositionEnd(Context, Ev.Text, MessageHandler);
			break;
		case EImeEventKind::DirectCommit:
			HandleDirectCommit(Context, Ev.Text, MessageHandler);
			break;
		}
	}
}

void FWasmTextInputMethodSystem::HandleCompositionStart(const TSharedPtr<ITextInputMethodContext>& Context)
{
	if (!Context.IsValid() || Context->IsReadOnly())
	{
		return;
	}
	uint32 SelBegin = 0, SelLen = 0;
	ITextInputMethodContext::ECaretPosition CaretPos = ITextInputMethodContext::ECaretPosition::Ending;
	Context->GetSelectionRange(SelBegin, SelLen, CaretPos);
	if (SelLen > 0)
	{
		Context->SetTextInRange(SelBegin, SelLen, FString());
		Context->SetSelectionRange(SelBegin, 0, ITextInputMethodContext::ECaretPosition::Ending);
	}
	CompositionBeginIndex = SelBegin;
	CompositionLength = 0;
	bIsComposingInContext = true;
	Context->BeginComposition();
	Context->UpdateCompositionRange(static_cast<int32>(CompositionBeginIndex), 0);
}

void FWasmTextInputMethodSystem::HandleCompositionUpdate(const TSharedPtr<ITextInputMethodContext>& Context, const FString& Text)
{
	if (!Context.IsValid() || Context->IsReadOnly())
	{
		return;
	}
	if (!bIsComposingInContext)
	{
		HandleCompositionStart(Context);
	}
	Context->SetTextInRange(CompositionBeginIndex, CompositionLength, Text);
	CompositionLength = static_cast<uint32>(Text.Len());
	Context->UpdateCompositionRange(static_cast<int32>(CompositionBeginIndex), CompositionLength);
	Context->SetSelectionRange(CompositionBeginIndex + CompositionLength, 0, ITextInputMethodContext::ECaretPosition::Ending);
	SyncCaretBoundsToBrowser();
}

void FWasmTextInputMethodSystem::HandleCompositionEnd(
	const TSharedPtr<ITextInputMethodContext>& Context,
	const FString& Text,
	const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler)
{
	if (Context.IsValid() && !Context->IsReadOnly())
	{
		if (bIsComposingInContext)
		{
			Context->SetTextInRange(CompositionBeginIndex, CompositionLength, Text);
			const uint32 EndIndex = CompositionBeginIndex + static_cast<uint32>(Text.Len());
			Context->SetSelectionRange(EndIndex, 0, ITextInputMethodContext::ECaretPosition::Ending);
			Context->EndComposition();
			bIsComposingInContext = false;
			CompositionLength = 0;
			SyncCaretBoundsToBrowser();
			return;
		}
		if (!Text.IsEmpty())
		{
			uint32 SelBegin = 0, SelLen = 0;
			ITextInputMethodContext::ECaretPosition CaretPos = ITextInputMethodContext::ECaretPosition::Ending;
			Context->GetSelectionRange(SelBegin, SelLen, CaretPos);
			Context->SetTextInRange(SelBegin, SelLen, Text);
			Context->SetSelectionRange(SelBegin + static_cast<uint32>(Text.Len()), 0, ITextInputMethodContext::ECaretPosition::Ending);
			SyncCaretBoundsToBrowser();
			return;
		}
	}

	bIsComposingInContext = false;
	CompositionLength = 0;

	// Fallback for custom widgets that do not register an ITextInputMethodContext
	for (TCHAR Ch : Text)
	{
		if (Ch != 0)
		{
			MessageHandler->OnKeyChar(Ch, false);
		}
	}
}

void FWasmTextInputMethodSystem::HandleDirectCommit(
	const TSharedPtr<ITextInputMethodContext>& Context,
	const FString& Text,
	const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler)
{
	if (Context.IsValid() && !Context->IsReadOnly())
	{
		uint32 SelBegin = 0, SelLen = 0;
		ITextInputMethodContext::ECaretPosition CaretPos = ITextInputMethodContext::ECaretPosition::Ending;
		Context->GetSelectionRange(SelBegin, SelLen, CaretPos);
		Context->SetTextInRange(SelBegin, SelLen, Text);
		Context->SetSelectionRange(SelBegin + static_cast<uint32>(Text.Len()), 0, ITextInputMethodContext::ECaretPosition::Ending);
		SyncCaretBoundsToBrowser();
		return;
	}
	for (TCHAR Ch : Text)
	{
		if (Ch != 0)
		{
			MessageHandler->OnKeyChar(Ch, false);
		}
	}
}
