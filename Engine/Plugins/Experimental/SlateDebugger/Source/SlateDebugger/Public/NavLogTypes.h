// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Input/Events.h"           // EFocusCause
#include "Types/SlateEnums.h"       // EUINavigation, ENavigationGenesis
#include "Debugging/SlateDebugging.h" // ESlateDebuggingNavigationMethod, ESlateDebuggingInputEvent
#include "NavLogTypes.generated.h"

class SWidget;
class FWidgetPath;
class FWeakWidgetPath;

UENUM()
enum class ENavLogEventType : uint8
{
	Input, AttemptNavigation, ExecuteNavigation, FocusChanging, FocusReceived, FocusLost
};

USTRUCT(BlueprintType)
struct FNavLogWidgetRef
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString ClassName;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString DebugName;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString WidgetId;
};

/** One piece of context a focus-context provider attached to a FocusReceived record. See ISlateDebuggerFocusContextProvider. */
USTRUCT(BlueprintType)
struct FNavLogContextEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString Source;   // the provider, e.g. "CommonUI"
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString Key;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString Value;
};

USTRUCT(BlueprintType)
struct FNavLogNavCandidate
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogWidgetRef Widget;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString Reason;    // HittestGridDebuggingText, e.g. "Valid", "DoesNotIntersect"
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") bool bIsWinner = false;
};

USTRUCT(BlueprintType)
struct FNavLogRecord
{
	GENERATED_BODY()

	// Envelope
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int64 Seq = 0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int64 FrameCounter = 0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") double TimeSeconds = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int32 UserIndex = -1;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") ENavLogEventType EventType = ENavLogEventType::Input;

	// Focus
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString FocusCause;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogWidgetRef OldWidget;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogWidgetRef NewWidget;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") TArray<FNavLogWidgetRef> NewWidgetPath;

	// Navigation
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString NavDirection;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString NavGenesis;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString NavMethod;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogWidgetRef SourceWidget;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogWidgetRef DestinationWidget;

	// Hit-test candidates considered for this navigation (AttemptNavigation records only).
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") TArray<FNavLogNavCandidate> NavCandidates;

	// Input
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FName KeyName;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString InputEventName;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogWidgetRef HandlerWidget;

	// Provider context + stack (focus records)
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") TArray<FNavLogContextEntry> Context;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") TArray<FString> Callstack;

	// Raw return addresses captured cheaply at record time (FPlatformStackWalk::CaptureStackBackTrace).
	// Symbolicated to Callstack (function names) lazily at query time. Intentionally NOT a UPROPERTY:
	// not reflected/serialized/exposed to MCP, but copies with the struct through the ring buffer.
	TArray<uint64> CallstackAddrs;
};

USTRUCT(BlueprintType)
struct FNavLogTimelineEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int64 Seq = 0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int64 FrameCounter = 0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") double TimeSeconds = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int32 UserIndex = -1;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") ENavLogEventType EventType = ENavLogEventType::Input;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString FocusCause;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString KeyName;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString NavDirection;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString FromLeaf;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString ToLeaf;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") bool bHasContext = false;
};

USTRUCT(BlueprintType)
struct FFocusPathResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") bool bFound = false;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogRecord FocusRecord;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogRecord NavigationRecord;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FNavLogRecord InputRecord;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") TArray<FNavLogContextEntry> Context;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") TArray<FString> Callstack;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") bool bCorrelationAmbiguous = false;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") FString Summary;
};

USTRUCT(BlueprintType)
struct FNavLogStatus
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") bool bRecording = false;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int32 RecordCount = 0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") int32 DroppedCount = 0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") double FirstTimeSeconds = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="SlateNav") double LastTimeSeconds = 0.0;
};

namespace NavLogTypes
{
	FNavLogWidgetRef MakeWidgetRef(const SWidget* W);
	void BuildPathFromWidgetPath(const FWidgetPath& Path, TArray<FNavLogWidgetRef>& Out);

	// Single shared enum->string mapping for event types.
	const TCHAR* EventTypeName(ENavLogEventType T);

	// Bitset (indexed by (int32)ENavLogEventType) of the event types shown by default:
	// the three focus events + the two navigation events on, Input off. Preserves the
	// window's historical default (Focus + Nav visible, Input hidden).
	TBitArray<> DefaultEnabledEventTypes();

	// Build the candidate list from (widget, reason) pairs the hit-test grid considered.
	// Marks the entry matching Winner with bIsWinner; if Winner is non-null and not among
	// Considered, appends a winner entry. Winner==nullptr flags none.
	TArray<FNavLogNavCandidate> BuildNavCandidates(
		const TArray<TPair<const SWidget*, FString>>& Considered, const SWidget* Winner);
}
