// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge CJK IME & Mobile Virtual Keyboard Text Input Method System for WebAssembly.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "GenericPlatform/ITextInputMethodSystem.h"
#include <atomic>

/**
 * Clean-room browser IME & mobile soft keyboard bridge implementing UE's ITextInputMethodSystem.
 *
 * - Syncs Slate editable text focus & caret screen coordinates to the page's hidden IME proxy
 *   textarea (`wasm-ime.js`) so CJK candidate popups anchor accurately and mobile keyboards appear.
 * - Handles `compositionstart`, `compositionupdate`, `compositionend`, and direct `input` commits
 *   thread-safely via lock-free MPSC queue drained on the GameThread in FWasmApplication::PumpMessages.
 * - Memory64-safe (`double` pointer ABI) and Closure-safe (bracket property access in EM_JS).
 */
class FWasmTextInputMethodSystem : public ITextInputMethodSystem
{
public:
	FWasmTextInputMethodSystem();
	virtual ~FWasmTextInputMethodSystem() override;

	/** Installs browser main-thread IME hooks into window.ueIme. */
	void Initialize();

	/** Returns true while the browser IME is actively composing (used by OnKey to suppress keyCode 229). */
	static bool IsBrowserComposing();

	/** GameThread: drains queued IME composition / commit events into Slate or MessageHandler->OnKeyChar. */
	void TickGameThread(const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler);

	/** Internal thread-safe entrypoints invoked by Emscripten exports on the browser main thread. */
	void EnqueueCompositionStart();
	void EnqueueCompositionUpdate(FString&& Text);
	void EnqueueCompositionEnd(FString&& Text);
	void EnqueueDirectTextCommit(FString&& Text);

	// ITextInputMethodSystem interface
	virtual void ApplyDefaults(const TSharedRef<FGenericWindow>& InWindow) override;
	virtual TSharedPtr<ITextInputMethodChangeNotifier> RegisterContext(const TSharedRef<ITextInputMethodContext>& Context) override;
	virtual void UnregisterContext(const TSharedRef<ITextInputMethodContext>& Context) override;
	virtual void ActivateContext(const TSharedRef<ITextInputMethodContext>& Context) override;
	virtual void DeactivateContext(const TSharedRef<ITextInputMethodContext>& Context) override;
	virtual bool IsActiveContext(const TSharedRef<ITextInputMethodContext>& Context) const override;
	virtual bool HasActiveContext() const override;

	/** Notifier helper: pushes updated caret coordinates to the browser IME textarea. */
	void SyncCaretBoundsToBrowser();

private:
	enum class EImeEventKind : uint8
	{
		CompositionStart,
		CompositionUpdate,
		CompositionEnd,
		DirectCommit,
	};

	struct FImeEvent
	{
		EImeEventKind Kind = EImeEventKind::DirectCommit;
		FString Text;
	};

	void HandleCompositionStart(const TSharedPtr<ITextInputMethodContext>& Context);
	void HandleCompositionUpdate(const TSharedPtr<ITextInputMethodContext>& Context, const FString& Text);
	void HandleCompositionEnd(const TSharedPtr<ITextInputMethodContext>& Context, const FString& Text, const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler);
	void HandleDirectCommit(const TSharedPtr<ITextInputMethodContext>& Context, const FString& Text, const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler);

	TWeakPtr<ITextInputMethodContext> ActiveContext;
	TQueue<FImeEvent, EQueueMode::Mpsc> PendingEvents;

	// GameThread-only composition tracking within ActiveContext
	bool bIsComposingInContext = false;
	uint32 CompositionBeginIndex = 0;
	uint32 CompositionLength = 0;
};
