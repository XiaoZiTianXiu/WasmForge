// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/RingBuffer.h"
#include "CoreTypes.h"
#include "Debugging/SlateDebugging.h"
#include "Debugging/UMGDebugging.h"
#include "Debugging/WidgetLifetimeLogTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/Function.h"

#define UE_API UMGEDITOR_API

class UUserWidget;
struct FSlateDebuggingInvalidateArgs;

/**
 * Records user widget lifetime events into a ring buffer. Constructed and Destructed mirror
 * NativeConstruct and NativeDestruct, Rebuilt mirrors OnWidgetRebuilt, Invalidated is opt-in and
 * root-only. Design-time widgets are never recorded; garbage collection is not observed. Game-thread only.
 *
 * Owned by UUMGDebuggerSubsystem, which exposes it to scripts and AI tools.
 */
class FWidgetLifetimeRecorder final
{
public:
	UE_API ~FWidgetLifetimeRecorder();

	static constexpr int32 MinBufferSize = 64;
	static constexpr int32 DefaultBufferSize = 16384;
	static constexpr int32 MaxBufferSize = 1048576;

	/** Hooks the engine broadcasts and discards earlier events. */
	UE_API void Start(int32 InBufferSize, bool bInCaptureInvalidations = false);

	/** Unhooks the engine broadcasts; events stay queryable until Clear or Start. */
	UE_API void Stop();

	bool IsRecording() const { return bRecording; }
	bool IsCapturingInvalidations() const { return bRecording && bInvalidationCaptureEnabled; }
	UE_API void Clear();
	UE_API FUMGWidgetLifetimeLogStatus GetStatus() const;

	/** Visits retained events newest first until Visitor returns false, so filters read in place. */
	UE_API void ForEachEventNewestFirst(TFunctionRef<bool(const FUMGWidgetLifetimeEvent&)> Visitor) const;

	/** Next sequence number; resets on Start and Clear. Cheap change probe for pollers. */
	int64 GetNextSeq() const { return NextSeq; }

	/** Bumped by every Start and Clear so a poller can tell its rows belong to a dead session. */
	int64 GetEpoch() const { return Epoch; }

	/** Retained events with Seq > AfterSeq, oldest first. INDEX_NONE returns everything. */
	UE_API void GetEventsAfterSeq(int64 AfterSeq, TArray<FUMGWidgetLifetimeEvent>& Out) const;

	/** False if Seq was never recorded or has been evicted. */
	UE_API bool TryGetEventBySeq(int64 Seq, FUMGWidgetLifetimeEvent& OutEvent) const;

private:
	void OnUserWidgetConstructed(const UE::UMG::FDebugging::FUserWidgetLifetimeArgs& Args);
	void OnUserWidgetDestructed(const UE::UMG::FDebugging::FUserWidgetLifetimeArgs& Args);
	void OnUserWidgetRebuilt(const UE::UMG::FDebugging::FUserWidgetLifetimeArgs& Args);
#if WITH_SLATE_DEBUGGING
	void OnSlateWidgetInvalidated(const FSlateDebuggingInvalidateArgs& Args);
#endif

	/** Stamps Seq and stores the event, evicting the oldest when full. */
	void AddEvent(FUMGWidgetLifetimeEvent&& Event);

	/** Index of the first retained event with Seq > AfterSeq, or Num(). Arithmetic: retained Seqs are contiguous. */
	int32 FindFirstIndexAfterSeq(int64 AfterSeq) const;

	bool bRecording = false;
	bool bInvalidationCaptureEnabled = false;
	FDelegateHandle ConstructHandle;
	FDelegateHandle DestructHandle;
	FDelegateHandle RebuiltHandle;
	FDelegateHandle InvalidateHandle;

	/** Oldest first. TRingBuffer grows on Add, so AddEvent evicts the front at BufferCapacity. */
	TRingBuffer<FUMGWidgetLifetimeEvent> Buffer;

	/** Set by Start; Clear keeps it. */
	int32 BufferCapacity = 0;

	/** Events evicted since the last Start or Clear. */
	int32 DroppedCount = 0;

	int64 NextSeq = 0;
	int64 Epoch = 0;
};

#undef UE_API
