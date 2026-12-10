// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeRunState.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasJsonRead.h"
#include "Misc/DateTime.h"

FUnrealCanvasNodeRunState FUnrealCanvasNodeRunState::FromNodeJson(const TSharedPtr<FJsonObject>& NodeJson)
{
	FUnrealCanvasNodeRunState Out;
	if (!NodeJson.IsValid())
	{
		return Out;
	}

	Out.RawStatus = UnrealCanvasJson::ReadString(NodeJson, TEXT("status"));
	Out.Status = ParseStatus(Out.RawStatus);
	Out.ErrorMessage = UnrealCanvasJson::ReadString(NodeJson, TEXT("errorMessage"));
	Out.StatusMessage = UnrealCanvasJson::ReadString(NodeJson, TEXT("statusMessage"));
	Out.RunStartedAtMs = UnrealCanvasJson::ReadNumber(NodeJson, TEXT("runStartedAt")).Get(0.0);
	Out.RunDurationMs = UnrealCanvasJson::ReadNumber(NodeJson, TEXT("runDuration")).Get(0.0);

	// `progress: null` is how the web spells "running, but the provider does not report progress", and
	// TryGetNumberField refuses a null -- which is exactly the answer wanted: unset, not zero.
	if (const TOptional<double> Progress = UnrealCanvasJson::ReadNumber(NodeJson, TEXT("progress")); Progress.IsSet())
	{
		Out.Progress = static_cast<float>(Progress.GetValue());
	}

	return Out;
}

EUnrealCanvasNodeStatus FUnrealCanvasNodeRunState::ParseStatus(const FString& Status)
{
	if (Status.Equals(TEXT("running"), ESearchCase::IgnoreCase))
	{
		return EUnrealCanvasNodeStatus::Running;
	}
	if (Status.Equals(TEXT("streaming"), ESearchCase::IgnoreCase))
	{
		return EUnrealCanvasNodeStatus::Streaming;
	}
	if (Status.Equals(TEXT("done"), ESearchCase::IgnoreCase))
	{
		return EUnrealCanvasNodeStatus::Done;
	}
	if (Status.Equals(TEXT("error"), ESearchCase::IgnoreCase))
	{
		return EUnrealCanvasNodeStatus::Error;
	}
	return EUnrealCanvasNodeStatus::Idle;
}

const TCHAR* FUnrealCanvasNodeRunState::StatusToString(EUnrealCanvasNodeStatus InStatus)
{
	switch (InStatus)
	{
	case EUnrealCanvasNodeStatus::Running:   return TEXT("running");
	case EUnrealCanvasNodeStatus::Streaming: return TEXT("streaming");
	case EUnrealCanvasNodeStatus::Done:      return TEXT("done");
	case EUnrealCanvasNodeStatus::Error:     return TEXT("error");
	default:                           return TEXT("idle");
	}
}

FString FUnrealCanvasNodeRunState::FormatElapsed(double ElapsedMs)
{
	// Floor, and floor before the split, so the minute rolls over exactly when the second does. A
	// round here would show "1:60".
	const int64 TotalSeconds = static_cast<int64>(FMath::FloorToDouble(FMath::Max(0.0, ElapsedMs) / 1000.0));
	return FString::Printf(TEXT("%lld:%02lld"), TotalSeconds / 60, TotalSeconds % 60);
}

FString FUnrealCanvasNodeRunState::ElapsedText(double NowMs) const
{
	if (!IsRunning() || RunStartedAtMs <= 0.0)
	{
		return FString();
	}
	return FormatElapsed(NowMs - RunStartedAtMs);
}

FString FUnrealCanvasNodeRunState::ProgressText() const
{
	if (!IsRunning() || !Progress.IsSet())
	{
		return FString();
	}
	return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Progress.GetValue() * 100.f));
}

double FUnrealCanvasNodeRunState::NowMs()
{
	// Unix-epoch milliseconds, matching what the document's `runStartedAt` holds (JS `Date.now()`).
	// FPlatformTime would be cheaper and is the wrong clock: it counts from process start, so every
	// elapsed time would be wrong by however long the editor has been open.
	//
	// The decimal form, not ToUnixTimestamp(): the integer one truncates to whole seconds, which would
	// quantise every elapsed measurement to a second before it was ever formatted into one.
	return FDateTime::UtcNow().ToUnixTimestampDecimal() * 1000.0;
}
