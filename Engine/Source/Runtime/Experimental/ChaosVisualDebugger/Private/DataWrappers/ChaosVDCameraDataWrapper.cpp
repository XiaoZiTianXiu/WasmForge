// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataWrappers/ChaosVDCameraDataWrapper.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDCameraDataWrapper)

FStringView FChaosVDCameraDataWrapper::WrapperTypeName = TEXT("FChaosVDCameraDataWrapper");

bool FChaosVDCameraDataWrapper::Serialize(FArchive& Ar)
{
	Ar << Camera.CameraName;
	Ar << Camera.ActorName;
	Ar << Camera.ActorAssetPath;
	Ar << Camera.MapAssetPath;
	Ar << Position;
	Ar << Rotation;
	Ar << FOV;
	
	return !Ar.IsError();
}

