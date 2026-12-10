// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugging/UMGDebuggerSubsystem.h"

#include "Debugging/SWidgetLifetimeLogWindow.h"
#include "Debugging/WidgetLifetimeEventTypeNames.h"
#include "Debugging/WidgetLifetimeRecorder.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Widgets/Docking/SDockTab.h"

UUMGDebuggerSubsystem* UUMGDebuggerSubsystem::Get()
{
	return GEditor ? GEditor->GetEditorSubsystem<UUMGDebuggerSubsystem>() : nullptr;
}

UObject* UUMGDebuggerSubsystem::ResolveToolDispatchTarget() const
{
	return Get();
}

void UUMGDebuggerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	WidgetLifetimeRecorder = MakeUnique<FWidgetLifetimeRecorder>();
}

void UUMGDebuggerSubsystem::Deinitialize()
{
	WidgetLifetimeRecorder.Reset();
	Super::Deinitialize();
}

FWidgetLifetimeRecorder& UUMGDebuggerSubsystem::GetWidgetLifetimeRecorder() const
{
	return *WidgetLifetimeRecorder;
}

void UUMGDebuggerSubsystem::StartWidgetLifetimeLogging(int32 BufferSize, bool bCaptureInvalidations)
{
	if (BufferSize < FWidgetLifetimeRecorder::MinBufferSize || BufferSize > FWidgetLifetimeRecorder::MaxBufferSize)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("StartWidgetLifetimeLogging: BufferSize must be between %d and %d events, got %d."),
			FWidgetLifetimeRecorder::MinBufferSize, FWidgetLifetimeRecorder::MaxBufferSize, BufferSize));
		return;
	}

	WidgetLifetimeRecorder->Start(BufferSize, bCaptureInvalidations);
}

void UUMGDebuggerSubsystem::StopWidgetLifetimeLogging()
{
	WidgetLifetimeRecorder->Stop();
}

void UUMGDebuggerSubsystem::ClearWidgetLifetimeLog()
{
	WidgetLifetimeRecorder->Clear();
}

FUMGWidgetLifetimeLogStatus UUMGDebuggerSubsystem::GetWidgetLifetimeLogStatus() const
{
	return WidgetLifetimeRecorder->GetStatus();
}

TArray<FUMGWidgetLifetimeEvent> UUMGDebuggerSubsystem::GetWidgetLifetimeEvents(const FString& NameFilter, const FString& ClassFilter, const FString& EventTypeFilter, int32 MaxCount, int32 PlayerFilter) const
{
	EUMGWidgetLifetimeEventType WantedEventType = EUMGWidgetLifetimeEventType::Constructed;
	const bool bFilterByEventType = !EventTypeFilter.IsEmpty();
	if (bFilterByEventType && !UE::UMGEditor::TryParseWidgetLifetimeEventType(*EventTypeFilter, WantedEventType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetWidgetLifetimeEvents: EventTypeFilter must be %s, or empty, got '%s'."),
			*UE::UMGEditor::JoinLifetimeEventTypeNames(TEXT(", ")), *EventTypeFilter));
		return {};
	}

	TArray<FUMGWidgetLifetimeEvent> Result;
	WidgetLifetimeRecorder->ForEachEventNewestFirst(
		[&Result, &NameFilter, &ClassFilter, bFilterByEventType, WantedEventType, MaxCount, PlayerFilter](const FUMGWidgetLifetimeEvent& Event)
		{
			if (bFilterByEventType && Event.EventType != WantedEventType)
			{
				return true;
			}
			if (PlayerFilter >= 0 && Event.PlayerIndex != PlayerFilter)
			{
				return true;
			}
			if (!NameFilter.IsEmpty() && !Event.WidgetName.Contains(NameFilter, ESearchCase::IgnoreCase))
			{
				return true;
			}
			if (!ClassFilter.IsEmpty() && !Event.ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase))
			{
				return true;
			}
			Result.Add(Event);
			return MaxCount <= 0 || Result.Num() < MaxCount;
		});

	return Result;
}

bool UUMGDebuggerSubsystem::ShowWidgetLifetimeLogWindow()
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}

	const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(UE::UMGEditor::WidgetLifetimeLogTabId));
	return Tab.IsValid();
}
