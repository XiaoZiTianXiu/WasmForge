// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"

/** A policy applies only when the trainer reports usable partial output. */
enum class EMLDeformerTrainingCancellationPolicy : uint8
{
	Discard,
	KeepUsable
};

/** Game-thread training control with a file channel for hosts blocked on editor dispatch. */
struct MLDEFORMERFRAMEWORKEDITOR_API FMLDeformerTrainingControl
{
	FString JobId;
	FString ProgressPath;
	FString CancelPath;
	EMLDeformerTrainingCancellationPolicy Policy = EMLDeformerTrainingCancellationPolicy::Discard;
	int32 CompletedIterations = 0;
	int32 TotalIterations = 0;
	int32 CancelAfterIterations = INDEX_NONE;
	int32 TrainerResult = INDEX_NONE;
	bool bCancelRequested = false;
	bool bOutputCommitted = false;
	double LastWriteTime = 0.0;

	bool ShouldCancel();
	void UpdateProgress(int32 InCompletedIterations, int32 InTotalIterations);
	bool Publish(const FString& Status);
};
