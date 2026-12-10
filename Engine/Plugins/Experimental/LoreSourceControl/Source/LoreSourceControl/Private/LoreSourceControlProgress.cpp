// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlProgress.h"
#include "ScopedSourceControlProgress.h"
#include "HAL/PlatformTime.h"

#if SOURCE_CONTROL_WITH_SLATE
#include "Misc/App.h"
#include "Framework/Application/SlateApplication.h"
#endif

FLoreScopedSourceControlProgress::FLoreScopedSourceControlProgress(const FLoreSourceControlCommand& InCommand)
	: Message(InCommand.Operation->GetInProgressString())
	, TimeCreated(FPlatformTime::Seconds())
	, TimeUntilDialogShown(GIsSlowTask ? 0.f : 0.75f)
{
	if (!GIsSlowTask)
	{
		// The URCv2 API calls don't report progress from 0% to 100%.
		// Instead, there could be multiple sub operations that each report progress from 0% to 100%.
		// To avoid a separate progress dialog from popping up for each sub operation, create a root one.
	
		RootTask = MakeShared<FScopedSlowTask>(1.f, Message);
		RootTask->Visibility = ESlowTaskVisibility::ForceVisible;
		RootTask->EnterProgressFrame(1.f);
		RootTask->MakeDialogDelayed(TimeUntilDialogShown);
		RootTask->ForceRefresh();
	}
}

FLoreScopedSourceControlProgress::FLoreScopedSourceControlProgress(const FText& InMessage)
	: Message(InMessage)
	, TimeCreated(FPlatformTime::Seconds())
	, TimeUntilDialogShown(GIsSlowTask ? 0.f : 0.75f)
{
	if (!GIsSlowTask)
	{
		RootTask = MakeShared<FScopedSlowTask>(1.f, Message);
		RootTask->Visibility = ESlowTaskVisibility::ForceVisible;
		RootTask->EnterProgressFrame(1.f);
		RootTask->MakeDialogDelayed(TimeUntilDialogShown);
		RootTask->ForceRefresh();
	}
}

FLoreScopedSourceControlProgress::~FLoreScopedSourceControlProgress()
{
	Empty(Tasks);

	RootTask.Reset();
}

void FLoreScopedSourceControlProgress::Tick()
{
	check(IsInGameThread());

	ReceivedProgressInfosLock.Lock();
	{
		if (ReceivedProgressInfos.Num() > 0)
		{
			if (GuidV2 == ReceivedProgressInfos[0].Message)
			{
				if (ensure(Tasks.Num() > 0))
				{
					const float CurTicks = static_cast<float>(ReceivedProgressInfos[0].CurTicks);
					const float TaskCurTicks = Tasks[0]->CompletedWork;
					const float DeltaTicks = CurTicks - TaskCurTicks;

					Tasks[0]->EnterProgressFrame(DeltaTicks);
					Tasks[0]->EnterProgressFrame(0.f);
				}
			}
			else
			{
				Empty(Tasks);

				const float CurTicks = static_cast<float>(ReceivedProgressInfos[0].CurTicks);
				const float MaxTicks = static_cast<float>(ReceivedProgressInfos[0].MaxTicks);

				const FText DefaultMessage = RootTask.IsValid() ? FText::GetEmpty() : Message;

				TSharedPtr<FScopedSlowTask> Task = MakeShared<FScopedSlowTask>(MaxTicks, DefaultMessage);
				Task->EnterProgressFrame(CurTicks);
				Task->EnterProgressFrame(0.f);
				Task->ForceRefresh();
				Tasks.Add(Task);

				GuidV2 = ReceivedProgressInfos[0].Message;
			}
		}
	}
	ReceivedProgressInfosLock.Unlock();

	if (RootTask.IsValid())
	{
		RootTask->TickProgress();
	}
	if (Tasks.Num() > 0)
	{
		Tasks[0]->TickProgress();
	}
}

void FLoreScopedSourceControlProgress::ReceiveProgress(LoreSchema::FProgress Progress)
{
	FScopeLock ScopedLock(&ReceivedProgressInfosLock);

	ReceivedProgressInfos.Empty();
	ReceivedProgressInfos.Add(Progress);
}

void FLoreScopedSourceControlProgress::Empty(TArray<TSharedPtr<FScopedSlowTask>>& InContainer)
{
	// FScopedSlowTasks need to be destroyed in reverse order to avoid hitting asserts.
	while (InContainer.Num() > 0)
	{
		InContainer.Pop();
	}
}