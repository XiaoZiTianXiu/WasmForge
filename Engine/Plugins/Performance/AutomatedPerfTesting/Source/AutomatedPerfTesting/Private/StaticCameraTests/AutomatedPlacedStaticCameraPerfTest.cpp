// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StaticCameraTests/AutomatedPlacedStaticCameraPerfTest.h"
#include "Kismet/GameplayStatics.h"
#include "StaticCameraTests/AutomatedPerfTestStaticCamera.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AutomatedPlacedStaticCameraPerfTest)

TArray<ACameraActor*> UAutomatedPlacedStaticCameraPerfTest::GetMapCameraActors()
{
	TArray<AActor*> FoundCameras;
	TArray<ACameraActor*> OutCameras;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AAutomatedPerfTestStaticCamera::StaticClass(), FoundCameras);

	for(AActor* Actor : FoundCameras)
	{
		if(ACameraActor* FoundCamera = Cast<ACameraActor>(Actor))
		{
			OutCameras.Add(FoundCamera);	
		}
	}

	return OutCameras;
}
