// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflinePythonInterface.h"
#include "AnimGenOfflineBoneMath.h"
#include "AnimGenOfflineLog.h"

bool UAnimGenOfflinePythonInterface::ValidateBoneArrays(int32 NumFrames, int32 InFrameRate,
                                                        const TArray<FString>& InBoneNames, const TArray<float>& PositionValues,
                                                        const TArray<float>& RotationValues)
{
	using namespace UE::AnimGenOffline;

	if (NumFrames <= 0 || InFrameRate <= 0)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePythonInterface::ValidateBoneArrays() - Invalid NumFrames ({NumFrames}) or InFrameRate ({FrameRate}).",
			NumFrames, InFrameRate);
		return false;
	}

	// With no bones the expected counts collapse to zero and empty payloads would pass the size test below.
	if (InBoneNames.IsEmpty())
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePythonInterface::ValidateBoneArrays() - The bone name list is empty.");
		return false;
	}

	const int32 ExpectedPositionCount = NumFrames * InBoneNames.Num() * FAnimGenOfflineBoneMath::NumFloatsPerPos;
	const int32 ExpectedRotationCount = NumFrames * InBoneNames.Num() * FAnimGenOfflineBoneMath::NumFloatsPerRot;
	if (PositionValues.Num() != ExpectedPositionCount || RotationValues.Num() != ExpectedRotationCount)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePythonInterface::ValidateBoneArrays() - Array size mismatch. Positions {PosNum} "
			"(expected {PosExp}), rotations {RotNum} (expected {RotExp}).",
			PositionValues.Num(), ExpectedPositionCount, RotationValues.Num(), ExpectedRotationCount);
		return false;
	}

	return true;
}

void UAnimGenOfflinePythonInterface::StringsToBoneNames(const TArray<FString>& InBoneNames, TArray<FName>& OutBoneNames)
{
	const int32 NumBones = InBoneNames.Num();
	OutBoneNames.Reset();
	OutBoneNames.Reserve(NumBones);
	for (int32 Index = 0; Index < NumBones; ++Index)
	{
		OutBoneNames.Emplace(InBoneNames[Index]);
	}
}
