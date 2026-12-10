// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GoogleARCoreCameraIntrinsics.h"

#if PLATFORM_ANDROID
#include "arcore_c_api.h"
#endif

#include "GoogleARCoreAPI.h"

void UGoogleARCoreCameraIntrinsics::GetFocalLength(float &OutFX, float &OutFY)
{
	OutFX = CameraIntrinsics.FocalLength.X;
	OutFY = CameraIntrinsics.FocalLength.Y;
}

void UGoogleARCoreCameraIntrinsics::GetPrincipalPoint(float &OutCX, float &OutCY)
{
	OutCX = CameraIntrinsics.PrincipalPoint.X;
	OutCY = CameraIntrinsics.PrincipalPoint.Y;
}

void UGoogleARCoreCameraIntrinsics::GetImageDimensions(int32 &OutWidth, int32 &OutHeight)
{
	OutWidth = CameraIntrinsics.ImageResolution.X;
	OutHeight = CameraIntrinsics.ImageResolution.Y;
}

void UGoogleARCoreCameraIntrinsics::SetCameraIntrinsics(const FARCameraIntrinsics& InCameraIntrinsics)
{
	CameraIntrinsics = InCameraIntrinsics;
}
