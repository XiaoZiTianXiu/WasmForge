// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureToolset.h"

#include "Recording/SceneCaptureRecorder.h"
#include "SceneCaptureErrors.h"
#include "SceneCaptureRecordingTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

FSceneCaptureRecordingStatus USceneCaptureToolset::StartViewportRecording(const FSceneCaptureRecordingOptions& Options)
{
	FSceneCaptureRecordingStatus Status;
	FString Error;
	if (!UE::SceneCaptureToolset::Recording::FSceneCaptureRecorder::Get().Start(Options, {}, Status, Error))
	{
		UE::SceneCaptureToolset::RaiseCaptureError(FString::Printf(TEXT("StartViewportRecording: %s"), *Error));
		return FSceneCaptureRecordingStatus();
	}
	return Status;
}

UToolCallAsyncResultSceneCaptureRecording* USceneCaptureToolset::StopViewportRecording(const FGuid& RecordingId)
{
	UToolCallAsyncResultSceneCaptureRecording* Result = NewObject<UToolCallAsyncResultSceneCaptureRecording>();
	UE::SceneCaptureToolset::Recording::FSceneCaptureRecorder::Get().Stop(RecordingId, Result);
	return Result;
}

UToolCallAsyncResultSceneCaptureRecording* USceneCaptureToolset::RecordViewport(const FSceneCaptureRecordingOptions& Options, float DurationSeconds)
{
	UToolCallAsyncResultSceneCaptureRecording* Result = NewObject<UToolCallAsyncResultSceneCaptureRecording>();
	UE::SceneCaptureToolset::Recording::FSceneCaptureRecorder::Get().Record(Options, DurationSeconds, Result);
	return Result;
}

TArray<FSceneCaptureRecordingStatus> USceneCaptureToolset::ListViewportRecordings()
{
	return UE::SceneCaptureToolset::Recording::FSceneCaptureRecorder::Get().List();
}
