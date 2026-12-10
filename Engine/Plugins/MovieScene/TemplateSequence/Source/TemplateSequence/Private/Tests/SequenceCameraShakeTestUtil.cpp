// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequenceCameraShakeTestUtil.h"
#include "GameFramework/PlayerController.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequenceCameraShakeTestUtil)

FMinimalViewInfo USequenceCameraShakeTestUtil::GetCameraCachePOV(APlayerController* PlayerController)
{
	return PlayerController->PlayerCameraManager->GetCameraCacheView();
}

FMinimalViewInfo USequenceCameraShakeTestUtil::GetLastFrameCameraCachePOV(APlayerController* PlayerController)
{
	return PlayerController->PlayerCameraManager->GetLastFrameCameraCacheView();
}

bool USequenceCameraShakeTestUtil::GetPostProcessBlendCache(APlayerController* PlayerController, int32 PPIndex, FPostProcessSettings& OutPPSettings, float& OutPPBlendWeight)
{
	const TArray<FPostProcessSettings>* PPSettings;
	const TArray<float>* PPBlendWeights;
	PlayerController->PlayerCameraManager->GetCachedPostProcessBlends(PPSettings, PPBlendWeights);
	if (ensure(PPSettings && PPSettings->Num() > PPIndex && PPBlendWeights && PPBlendWeights->Num() > PPIndex))
	{
		OutPPSettings = (*PPSettings)[0];
		OutPPBlendWeight = (*PPBlendWeights)[0];
		return true;
	}
	return false;
}

