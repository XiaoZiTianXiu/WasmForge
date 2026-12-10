// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Pipeline/Node.h"
#include "Pipeline/PipelineData.h"

#include "AudioDrivenAnimationMood.h"

#define UE_API METAHUMANPIPELINECORE_API

class FSpeechAnimationSolverV4;

namespace UE::MetaHuman::Pipeline
{

class FRealtimeSpeechToAnimNode : public FNode
{
public:

	UE_API FRealtimeSpeechToAnimNode(const FString& InName);

	UE_API virtual bool Start(const TSharedPtr<FPipelineData>& InPipelineData) override;
	UE_API virtual bool Process(const TSharedPtr<FPipelineData>& InPipelineData) override;
	UE_API virtual bool End(const TSharedPtr<FPipelineData>& InPipelineData) override;

	UE_API bool LoadModels();

	UE_API void SetMood(EAudioDrivenAnimationMood InMood);
	UE_API EAudioDrivenAnimationMood GetMood(void);

	UE_API void SetMoodIntensity(float InMoodIntensity);
	UE_API float GetMoodIntensity(void);

	UE_API void SetLookahead(int32 InLookahead);
	UE_API int32 GetLookahead(void);

	UE_API void SetNNEBackend(const FString& InNNEBackend);
	UE_API FString GetNNEBackend(void) const;

	enum ErrorCode
	{
		FailedToInitialize = 0,
		UnsupportedNumberOfChannels,
		UnsupportedSampleRate,
		FailedToRun,
	};

private:

	TSharedPtr<FSpeechAnimationSolverV4> Solver = nullptr;

	FString NNEBackend;

	EAudioDrivenAnimationMood Mood = EAudioDrivenAnimationMood::AutoDetect;
	float MoodIntensity = 1.0;
	FCriticalSection MoodMutex;

	int32 Lookahead = 80;
	FCriticalSection LookaheadMutex;
};

}

#undef UE_API
