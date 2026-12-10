// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "NavLogTypes.h"
#include "NavLogRingBuffer.h"
#include "Debugging/SlateDebugging.h"
#include "Input/HittestGrid.h"

struct FNavLogRecorderConfig
{
	static constexpr int32 MinBufferSize = 64;
	static constexpr int32 MaxBufferSize = 1048576;

	bool bCaptureCallstack = true;
	bool bCaptureContext = true;     // ask registered ISlateDebuggerFocusContextProvider features for context on FocusReceived
	bool bIgnoreOwnEvents = true;   // drop FSlateDebugging events originating inside the Nav Logger tab
	bool bCaptureNavCandidates = true;   // bind FHittestGrid candidate delegate while recording
	int32 BufferSize = 16384;
};

#if WITH_SLATE_DEBUGGING
class FSlateNavigationRecorder : public FSlateDebugging::IWidgetInputRoutingEvent
{
public:
	virtual ~FSlateNavigationRecorder() = default;

	void Start(const FNavLogRecorderConfig& InConfig);
	void Stop();
	bool IsRecording() const { return bRecording; }
	void Clear();
	FNavLogStatus GetStatus() const;
	void GetRecordsNewestFirst(TArray<FNavLogRecord>& Out) const;

	// Look up a single record by sequence number (game thread). Returns false if evicted/absent.
	bool TryGetRecordBySeq(int64 Seq, FNavLogRecord& Out) const;

	// The seq the next recorded event will get. O(1) — cheap enough to poll every UI tick to
	// detect "anything new" (value climbed) or "buffer reset" (Start/Clear set it back to 0,
	// so the value goes backwards). Consumers compare it against the last value they saw.
	int64 GetNextSeq() const { return NextSeq; }

	// The Nav Logger tab registers its own root here so the recorder can drop events that
	// originate inside our own window (mirrors SWidgetEventLog::IsInsideWidgetReflector).
	void SetOwnWindowRoot(TWeakPtr<const SWidget> InRoot)
	{
		OwnWindowRoot = InRoot;
		OwnWindowRootRaw = InRoot.Pin().Get(); // identity token for ClearOwnWindowRootIf (compared only, never dereferenced)
	}
	// Relinquish the own-window root ONLY if Expected is still the registered owner. The window
	// destructor calls this: if a reopened tab already re-registered itself, this is a no-op so the
	// live window's self-filter stays intact. Compares raw identity because the weak pointer can't be
	// pinned during the owner's own destruction (Pin() would return null).
	void ClearOwnWindowRootIf(const SWidget* Expected)
	{
		if (OwnWindowRootRaw == Expected)
		{
			OwnWindowRoot = nullptr;
			OwnWindowRootRaw = nullptr;
		}
	}
	bool IsInsideOwnWindow(const SWidget* W) const;

	//~ IWidgetInputRoutingEvent
	virtual void OnProcessInput(ESlateDebuggingInputEvent Type, const FInputEvent& Event) override;
	virtual void OnPreProcessInput(ESlateDebuggingInputEvent, const TCHAR*, bool) override {}
	virtual void OnRouteInput(ESlateDebuggingInputEvent, const FName&) override {}
	virtual void OnInputEvent(ESlateDebuggingInputEvent InputEventType, const FReply& InReply, const TSharedPtr<SWidget>& HandlerWidget) override;
	virtual void OnInputRouted(ESlateDebuggingInputEvent) override {}
	virtual void OnInputProcessed(ESlateDebuggingInputEvent) override {}

private:
	FNavLogRecord BeginRecord(ENavLogEventType Type, int32 UserIndex);
	void OnFocusEvent(const FSlateDebuggingFocusEventArgs& Args);
	void OnAttemptNavigation(const FSlateDebuggingNavigationEventArgs& Args);
	void OnFindNextFocusableWidget(const FHittestGrid* Grid, const FHittestGrid::FDebuggingFindNextFocusableWidgetArgs& Args);

	struct FPendingCandidates
	{
		EUINavigation Direction = EUINavigation::Invalid;
		int32 UserIndex = -1;
		TArray<FNavLogNavCandidate> Candidates;
		bool bValid = false;
	};

	bool bRecording = false;
	FNavLogRecorderConfig Config;
	FNavLogRingBuffer Buffer;
	int64 NextSeq = 0;
	int32 PendingInputUser = -1; // last input user for input records
	FName PendingKeyName; // last key name for key input records (NAME_None for non-key input)
	TWeakPtr<const SWidget> OwnWindowRoot;
	const SWidget* OwnWindowRootRaw = nullptr; // identity of OwnWindowRoot's owner; compared only (see ClearOwnWindowRootIf), never dereferenced
	FPendingCandidates PendingCandidates;
};
#endif // WITH_SLATE_DEBUGGING
