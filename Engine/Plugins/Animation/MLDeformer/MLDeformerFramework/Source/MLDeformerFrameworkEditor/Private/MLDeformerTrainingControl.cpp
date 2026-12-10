// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerTrainingControl.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

bool FMLDeformerTrainingControl::ShouldCancel()
{
	bCancelRequested = bCancelRequested ||
		(CancelAfterIterations >= 0 && CompletedIterations >= CancelAfterIterations) ||
		(!CancelPath.IsEmpty() && IFileManager::Get().FileExists(*CancelPath));
	return bCancelRequested;
}

void FMLDeformerTrainingControl::UpdateProgress(int32 InCompletedIterations, int32 InTotalIterations)
{
	CompletedIterations = InCompletedIterations;
	TotalIterations = InTotalIterations;
	if (FPlatformTime::Seconds() - LastWriteTime >= 0.1 || CompletedIterations == TotalIterations)
	{
		Publish(TEXT("Running"));
	}
}

bool FMLDeformerTrainingControl::Publish(const FString& Status)
{
	if (ProgressPath.IsEmpty())
	{
		return false;
	}
	TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetStringField(TEXT("job_id"), JobId);
	Data->SetStringField(TEXT("status"), Status);
	Data->SetNumberField(TEXT("completed_iterations"), CompletedIterations);
	Data->SetNumberField(TEXT("total_iterations"), TotalIterations);
	Data->SetNumberField(TEXT("trainer_result"), TrainerResult);
	Data->SetBoolField(TEXT("cancel_requested"), bCancelRequested);
	Data->SetBoolField(TEXT("output_committed"), bOutputCommitted);
	Data->SetStringField(TEXT("cancellation_policy"),
		Policy == EMLDeformerTrainingCancellationPolicy::KeepUsable ? TEXT("KeepUsable") : TEXT("Discard"));
	FString Json;
	FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json));
	const FString TemporaryPath = ProgressPath + TEXT(".tmp");
	const bool bSaved = FFileHelper::SaveStringToFile(Json, *TemporaryPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
		IFileManager::Get().Move(*ProgressPath, *TemporaryPath, true, false);
	LastWriteTime = FPlatformTime::Seconds();
	return bSaved;
}
