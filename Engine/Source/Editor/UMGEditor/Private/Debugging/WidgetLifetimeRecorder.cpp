// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugging/WidgetLifetimeRecorder.h"

#include "Blueprint/UserWidget.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Slate/SObjectWidget.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "Widgets/InvalidateWidgetReason.h"
#include "Widgets/SWidget.h"

static_assert(UE_WITH_UMG_DEBUGGING,
	"FWidgetLifetimeRecorder drives UE::UMG::FDebugging, which is compiled out of non-editor Shipping and Test builds. "
	"UMGEditor is editor-only, so this should never fire.");

DEFINE_LOG_CATEGORY_STATIC(LogWidgetLifetime, Log, All);

namespace UE::UMG::Private
{
	/** Every hook fires on a live, fully constructed widget, so every field is safe to read. */
	static FUMGWidgetLifetimeEvent MakeLifetimeEvent(const UUserWidget& Widget, EUMGWidgetLifetimeEventType EventType)
	{
		FUMGWidgetLifetimeEvent Event;
		Event.TimeSeconds = FPlatformTime::Seconds();
		Event.FrameCounter = static_cast<int64>(GFrameCounter);
		Event.EventType = EventType;
		Event.WidgetName = Widget.GetName();
		Event.ClassName = Widget.GetClass()->GetName();
		Event.PathName = Widget.GetPathName();
		Event.ObjectId = FString::Printf(TEXT("%p"), &Widget);
		if (const ULocalPlayer* LocalPlayer = Widget.GetOwningLocalPlayer())
		{
			Event.PlayerIndex = LocalPlayer->GetLocalPlayerIndex();
			Event.PlatformUserId = LocalPlayer->GetPlatformUserId().GetInternalId();
		}
		if (const UWorld* World = Widget.GetWorld())
		{
			Event.PIEInstance = World->GetOutermost()->GetPIEInstanceID();
		}
		return Event;
	}

#if WITH_SLATE_DEBUGGING
	/** The user widget owning this root Slate widget, or null. Child invalidations propagate to the root, so the root suffices. */
	static const UUserWidget* GetUserWidgetForRoot(const SWidget* SlateWidget)
	{
		static const FName ObjectWidgetType("SObjectWidget");
		if (!SlateWidget || SlateWidget->GetType() != ObjectWidgetType)
		{
			return nullptr;
		}
		return static_cast<const SObjectWidget*>(SlateWidget)->GetWidgetObject();
	}
#endif
}

FWidgetLifetimeRecorder::~FWidgetLifetimeRecorder()
{
	Stop();
}

void FWidgetLifetimeRecorder::Start(int32 InBufferSize, bool bInCaptureInvalidations)
{
	check(IsInGameThread());

	Stop();

	BufferCapacity = FMath::Max(1, InBufferSize);
	Buffer.Empty(static_cast<uint32>(BufferCapacity));
	DroppedCount = 0;
	NextSeq = 0;
	++Epoch;

	ConstructHandle = UE::UMG::FDebugging::OnUserWidgetConstructed.AddRaw(this, &FWidgetLifetimeRecorder::OnUserWidgetConstructed);
	DestructHandle = UE::UMG::FDebugging::OnUserWidgetDestructed.AddRaw(this, &FWidgetLifetimeRecorder::OnUserWidgetDestructed);
	RebuiltHandle = UE::UMG::FDebugging::OnUserWidgetRebuilt.AddRaw(this, &FWidgetLifetimeRecorder::OnUserWidgetRebuilt);
	bInvalidationCaptureEnabled = bInCaptureInvalidations;
#if WITH_SLATE_DEBUGGING
	if (bInvalidationCaptureEnabled)
	{
		InvalidateHandle = FSlateDebugging::WidgetInvalidateEvent.AddRaw(this, &FWidgetLifetimeRecorder::OnSlateWidgetInvalidated);
	}
#else
	if (bInvalidationCaptureEnabled)
	{
		UE_LOGF(LogWidgetLifetime, Warning, "Invalidation capture was requested but WITH_SLATE_DEBUGGING is off in this build; no Invalidated events will be recorded.");
	}
#endif
	bRecording = true;

	UE_LOGF(LogWidgetLifetime, Log, "Widget lifetime logging started (buffer=%d, invalidations=%ls).",
		BufferCapacity, bInvalidationCaptureEnabled ? TEXT("on") : TEXT("off"));
}

void FWidgetLifetimeRecorder::Stop()
{
	check(IsInGameThread());

	if (!bRecording)
	{
		return;
	}

	bRecording = false;

	UE::UMG::FDebugging::OnUserWidgetConstructed.Remove(ConstructHandle);
	ConstructHandle.Reset();
	UE::UMG::FDebugging::OnUserWidgetDestructed.Remove(DestructHandle);
	DestructHandle.Reset();
	UE::UMG::FDebugging::OnUserWidgetRebuilt.Remove(RebuiltHandle);
	RebuiltHandle.Reset();
#if WITH_SLATE_DEBUGGING
	if (InvalidateHandle.IsValid())
	{
		FSlateDebugging::WidgetInvalidateEvent.Remove(InvalidateHandle);
		InvalidateHandle.Reset();
	}
#endif

	UE_LOGF(LogWidgetLifetime, Log, "Widget lifetime logging stopped.");
}

void FWidgetLifetimeRecorder::Clear()
{
	check(IsInGameThread());

	Buffer.Reset();
	DroppedCount = 0;
	NextSeq = 0;
	++Epoch;
}

FUMGWidgetLifetimeLogStatus FWidgetLifetimeRecorder::GetStatus() const
{
	check(IsInGameThread());

	FUMGWidgetLifetimeLogStatus Status;
	Status.bRecording = bRecording;
	Status.bCapturingInvalidations = IsCapturingInvalidations();
	Status.RecordCount = Buffer.Num();
	Status.DroppedCount = DroppedCount;
	if (!Buffer.IsEmpty())
	{
		Status.FirstTimeSeconds = Buffer.First().TimeSeconds;
		Status.LastTimeSeconds = Buffer.Last().TimeSeconds;
	}
	return Status;
}

void FWidgetLifetimeRecorder::ForEachEventNewestFirst(TFunctionRef<bool(const FUMGWidgetLifetimeEvent&)> Visitor) const
{
	check(IsInGameThread());

	for (int32 Index = Buffer.Num() - 1; Index >= 0; --Index)
	{
		if (!Visitor(Buffer[Index]))
		{
			return;
		}
	}
}

void FWidgetLifetimeRecorder::GetEventsAfterSeq(int64 AfterSeq, TArray<FUMGWidgetLifetimeEvent>& Out) const
{
	check(IsInGameThread());

	const int32 First = FindFirstIndexAfterSeq(AfterSeq);
	Out.Reset(Buffer.Num() - First);
	for (int32 Index = First; Index < Buffer.Num(); ++Index)
	{
		Out.Add(Buffer[Index]);
	}
}

bool FWidgetLifetimeRecorder::TryGetEventBySeq(int64 Seq, FUMGWidgetLifetimeEvent& OutEvent) const
{
	check(IsInGameThread());

	const int32 Index = FindFirstIndexAfterSeq(Seq - 1);
	if (Index >= Buffer.Num() || Buffer[Index].Seq != Seq)
	{
		return false;
	}

	OutEvent = Buffer[Index];
	return true;
}

int32 FWidgetLifetimeRecorder::FindFirstIndexAfterSeq(int64 AfterSeq) const
{
	if (Buffer.IsEmpty())
	{
		return 0;
	}

	const int64 FirstSeq = Buffer.First().Seq;
	const int64 Offset = AfterSeq + 1 - FirstSeq;
	return static_cast<int32>(FMath::Clamp<int64>(Offset, 0, Buffer.Num()));
}

void FWidgetLifetimeRecorder::OnUserWidgetConstructed(const UE::UMG::FDebugging::FUserWidgetLifetimeArgs& Args)
{
	check(IsInGameThread());

	if (Args.UserWidget)
	{
		AddEvent(UE::UMG::Private::MakeLifetimeEvent(*Args.UserWidget, EUMGWidgetLifetimeEventType::Constructed));
	}
}

void FWidgetLifetimeRecorder::OnUserWidgetDestructed(const UE::UMG::FDebugging::FUserWidgetLifetimeArgs& Args)
{
	check(IsInGameThread());

	if (Args.UserWidget)
	{
		AddEvent(UE::UMG::Private::MakeLifetimeEvent(*Args.UserWidget, EUMGWidgetLifetimeEventType::Destructed));
	}
}

void FWidgetLifetimeRecorder::OnUserWidgetRebuilt(const UE::UMG::FDebugging::FUserWidgetLifetimeArgs& Args)
{
	check(IsInGameThread());

	// Designer previews are rebuilt too but never reach NativeConstruct; keep them out of the log.
	if (Args.UserWidget && !Args.UserWidget->IsDesignTime())
	{
		AddEvent(UE::UMG::Private::MakeLifetimeEvent(*Args.UserWidget, EUMGWidgetLifetimeEventType::Rebuilt));
	}
}

#if WITH_SLATE_DEBUGGING
void FWidgetLifetimeRecorder::OnSlateWidgetInvalidated(const FSlateDebuggingInvalidateArgs& Args)
{
	if (!IsInGameThread())
	{
		return;
	}

	const UUserWidget* Widget = UE::UMG::Private::GetUserWidgetForRoot(Args.WidgetInvalidated);
	if (!Widget || Widget->IsDesignTime())
	{
		return;
	}

	FUMGWidgetLifetimeEvent Event = UE::UMG::Private::MakeLifetimeEvent(*Widget, EUMGWidgetLifetimeEventType::Invalidated);
	Event.Detail = Args.InvalidateWidgetReason != EInvalidateWidgetReason::None
		? LexToString(Args.InvalidateWidgetReason)
		: FString(TEXT("InvalidationRoot"));
	if (Args.WidgetInvalidateInvestigator)
	{
		Event.Detail += FString::Printf(TEXT(" by %s"), *Args.WidgetInvalidateInvestigator->GetTypeAsString());
	}
	AddEvent(MoveTemp(Event));
}
#endif

void FWidgetLifetimeRecorder::AddEvent(FUMGWidgetLifetimeEvent&& Event)
{
	Event.Seq = NextSeq++;

	if (!Buffer.IsEmpty() && Buffer.Num() >= BufferCapacity)
	{
		Buffer.PopFront();
		++DroppedCount;
	}
	Buffer.Add(MoveTemp(Event));
}
