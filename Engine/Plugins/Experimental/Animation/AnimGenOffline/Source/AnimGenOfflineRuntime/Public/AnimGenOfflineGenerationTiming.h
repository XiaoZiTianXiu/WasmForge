// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::AnimGenOffline
{
	// Enable AnimGenOffline.ProfileGeneration to log wall time for consecutive stages and the enclosing operation.
	// Operation and stage names must remain valid for the lifetime of the call.
	class ANIMGENOFFLINERUNTIME_API FAnimGenOfflineGenerationTiming
	{
	public:
		explicit FAnimGenOfflineGenerationTiming(const TCHAR* InOperation, int32 InNumFrames = 0, int32 InNumBones = 0);
		~FAnimGenOfflineGenerationTiming();

		FAnimGenOfflineGenerationTiming(const FAnimGenOfflineGenerationTiming&) = delete;
		FAnimGenOfflineGenerationTiming& operator=(const FAnimGenOfflineGenerationTiming&) = delete;

		// Records time since the previous stage or construction, excluding the previous log write.
		void RecordStage(const TCHAR* Stage);

	private:
		const TCHAR* Operation;
		int32 NumFrames;
		int32 NumBones;
		bool bEnabled;
		double StartSeconds = 0.0;
		double StageStartSeconds = 0.0;
	};
}
