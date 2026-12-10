// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlCommand.h"
#include "ILoreSourceControlWorker.h"
#include "ISourceControlModule.h"
#include "Modules/ModuleManager.h"

FLoreSourceControlCommand::FLoreSourceControlCommand(const TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe>& InOperation, const TSharedRef<class ILoreSourceControlWorker, ESPMode::ThreadSafe>& InWorker, const TArray<FString>& InFiles)
	: Operation(InOperation)
	, Worker(InWorker)
	, OperationCompleteDelegate()
	, ProgressReceiver(nullptr)
	, bExecuteProcessed(0)
	, bCommandCancelled(false)
	, bCommandSuccessful(false)
	, bConflictResolution(false)
	, bAutoReturnResults(true)
	, bAutoDelete(true)
	, bRemoteNotAvailable(false)
	, bRemoteNotAuthorized(false)
	, Concurrency(EConcurrency::Synchronous)
	, Files(InFiles)
	, UtcTimeCreated(FDateTime::UtcNow())
{
	check(IsInGameThread());
}

void FLoreSourceControlCommand::DoWork()
{
	Worker->Execute(*this);
	FPlatformAtomics::InterlockedExchange(&bExecuteProcessed, 1);
}

void FLoreSourceControlCommand::Abandon()
{
	FPlatformAtomics::InterlockedExchange(&bExecuteProcessed, 1);
}

void FLoreSourceControlCommand::DoThreadedWork()
{
	Concurrency = EConcurrency::Asynchronous;
	DoWork();
}

ECommandResult::Type FLoreSourceControlCommand::ReturnResults()
{
	// Save any messages that have accumulated
	for (FString& String : InfoMessages)
	{
		Operation->AddInfoMessge(FText::FromString(String));
	}
	for (FString& String : ErrorMessages)
	{
		Operation->AddErrorMessge(FText::FromString(String));
	}
	for (FString& Tag : Tags)
	{
		Operation->AddTag(Tag);
	}

	// Run the completion delegate if we have one bound
	ECommandResult::Type Result = ECommandResult::Failed;
	if (bCommandSuccessful)
	{
		Result = ECommandResult::Succeeded;
	}
	if (bCommandCancelled)
	{
		Result = ECommandResult::Cancelled;
	}
	OperationCompleteDelegate.ExecuteIfBound(Operation, Result);

	return Result;
}
