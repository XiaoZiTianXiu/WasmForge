// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModalTask.h"
#include "Perforce.h"
#include "OutputAdapters.h"

namespace UGSCore
{

class FFindStreamsTask : public IModalTask
{
public:
	TSharedRef<FPerforceConnection> Perforce;

	FFindStreamsTask(
		TSharedRef<FPerforceConnection> InPerforce,
		TSharedRef<FLineBasedTextWriter> InLog,
		TArray<FString>& OutStreams,
		const FString& StreamFilter);
	virtual ~FFindStreamsTask() override;

	virtual TSharedRef<FModalTaskResult> Run(FEvent* AbortEvent) override;

private:
	TSharedRef<FLineBasedTextWriter> Log;

	TArray<FString>& Streams;
	FString Filter;

	TSharedRef<FModalTaskResult> RunInternal(FEvent* AbortEvent);
};

} // namespace UGSCore
