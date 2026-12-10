// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "CaptureProgressNotifier.h"
#include "Templates/SharedPointer.h"

#include <atomic>

#include "CaptureCancellableAsyncResult.generated.h"

class FCaptureAsyncCallTracker;

/**
 * Progress of one asynchronous call, as a fraction. Shared with workers by reference, so a late report from a
 * worker that outlives the result object is harmless. Any thread.
 */
class FCaptureAsyncProgress
{
public:

	/** Sets the fraction done, clamped to 0..1. A negative value means "not known yet". */
	void Set(float InFraction)
	{
		Fraction.store(InFraction < 0.0f ? -1.0f : FMath::Clamp(InFraction, 0.0f, 1.0f));
	}

	/** Like Set, but ignores a value below the current one; for workers that report concurrently and out of order. */
	void Raise(float InFraction)
	{
		const float Clamped = FMath::Clamp(InFraction, 0.0f, 1.0f);
		float Current = Fraction.load();
		while (Clamped > Current && !Fraction.compare_exchange_weak(Current, Clamped))
		{
		}
	}

	float Get() const
	{
		return Fraction.load();
	}

private:

	std::atomic<float> Fraction = -1.0f;
};

namespace UE::CaptureManager
{

/** Formats an async-call error as "[Label] Message", so a script or AI caller can branch on the label. */
inline FString FormatAsyncError(const TCHAR* InLabel, const FString& InMessage)
{
	return FString::Printf(TEXT("[%s] %s"), InLabel, *InMessage);
}

/** Returns the message of an error made by FormatAsyncError without its "[Label] " prefix, for display. */
inline FString StripAsyncErrorLabel(const FString& InError)
{
	int32 CloseIndex = INDEX_NONE;
	if (InError.StartsWith(TEXT("[")) && InError.FindChar(TEXT(']'), CloseIndex))
	{
		return InError.Mid(CloseIndex + 1).TrimStart();
	}
	return InError;
}

}

//~ Lifecycle: the work runs off the game thread and this object is returned immediately. Nothing else is guaranteed
//~ to keep it alive across the async gap, so it roots itself in Start() and unroots in Finish(). Completion is
//~ first-wins (base class). Between Start() and EndWork() the call is also tracked, so it is canceled and waited for
//~ before the engine exits and destroys the UObjects its worker uses. The exit waits on the game thread, so the worker
//~ ends the tracking itself rather than leaving it to a game-thread continuation. Kept as a plain comment so it stays
//~ out of the model-visible schema.
/** Shared lifecycle, progress and cancellation for the Capture Manager async results. */
UCLASS(Abstract, MinimalAPI)
class UCaptureCancellableAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:

	/** Asks the running operation to stop. How a canceled call settles is described on the function that returned this result. */
	UFUNCTION(meta = (PythonCallable), Category = "CaptureManager")
	CAPTUREUTILSEDITOR_API void Cancel();

	/** Fraction of the work done so far, 0 to 1; -1 while it is not known. */
	UFUNCTION(meta = (PythonCallable), Category = "CaptureManager")
	CAPTUREUTILSEDITOR_API float GetProgress() const;

	/** Whether cancellation was requested through Cancel(), the progress toast, or the calling tool's cancellation token. Any thread. */
	CAPTUREUTILSEDITOR_API bool ShouldCancel() const;

	/** Progress shared with the workers of this call. Any thread. */
	const TSharedRef<FCaptureAsyncProgress>& GetProgressState() const
	{
		return Progress;
	}

	/**
	 * Roots this object for the duration of the async call, and tracks the call so it is canceled and waited for before
	 * the engine exits. Once the exit has begun, the call is canceled at once instead. Game thread.
	 */
	CAPTUREUTILSEDITOR_API void Start();

	/**
	 * Ends the tracking begun in Start(), so the exit stops waiting for this call. Call it from the worker once it no
	 * longer touches any UObject: the exit waits on the game thread, so it must not be left to a game-thread
	 * continuation. Any thread; idempotent.
	 */
	CAPTUREUTILSEDITOR_API void EndWork();

	/** Whether the engine exit cancels this call and waits for it, that is between Start() and EndWork(). Any thread. */
	CAPTUREUTILSEDITOR_API bool IsTrackedForExit() const;

	/** Calls EndWork() if not done yet, then releases the root taken in Start(). Any thread; idempotent. */
	CAPTUREUTILSEDITOR_API void Finish();

	/**
	 * Opens the non-modal progress toast for this call, with a Cancel button wired to Cancel(). Returns null for
	 * commandlets and unattended runs, where nobody is watching. Game thread.
	 */
	CAPTUREUTILSEDITOR_API TSharedPtr<FCaptureProgressNotifier> OpenProgressToast(
		const FText& InTitle,
		const FCaptureProgressNotifier::FFormatConfig& InFormatConfig = FCaptureProgressNotifier::FFormatConfig());

private:

	bool bRooted = false;
	std::atomic<bool> bCancelRequested = false;

	/** Written by Start() before the worker is launched, then only read. */
	TSharedPtr<FCaptureAsyncCallTracker> Tracker;

	TSharedRef<FCaptureAsyncProgress> Progress = MakeShared<FCaptureAsyncProgress>();
};
