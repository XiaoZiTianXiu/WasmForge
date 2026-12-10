// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SlateCore.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"

namespace UGSCore
{
	class IModalTask;
	class FModalTaskResult;
}

class SModalTaskWindow : public SWindow, private FRunnable
{
public:
	SLATE_BEGIN_ARGS(SModalTaskWindow) {}
		SLATE_ARGUMENT(FText, Title)
		SLATE_ARGUMENT(FText, Message)
		SLATE_ARGUMENT(TSharedPtr<UGSCore::IModalTask>, Task)
	SLATE_END_ARGS()

	TSharedPtr<UGSCore::FModalTaskResult> Result;

	SModalTaskWindow();
	~SModalTaskWindow();

	void Construct(const FArguments& InArgs);
	EActiveTimerReturnType OnTickTimer(double CurrentTime, float DeltaTime);

private:
	FEvent* AbortEvent;
	FEvent* CloseEvent;
	FRunnableThread* Thread;
	TSharedPtr<UGSCore::IModalTask> Task;

	virtual uint32 Run() override;
};

TSharedRef<UGSCore::FModalTaskResult> ExecuteModalTask(TSharedPtr<SWidget> Parent, TSharedRef<UGSCore::IModalTask> Task, const FText& InTitle, const FText& InMessage);
