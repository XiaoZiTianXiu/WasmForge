// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/CameraValueInterpolator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraValueInterpolator)

TUniquePtr<UE::Cameras::TCameraValueInterpolator<double>> UCameraValueInterpolator::BuildDoubleInterpolator() const
{
	return OnBuildDoubleInterpolator();
}

TUniquePtr<UE::Cameras::TCameraValueInterpolator<FVector2d>> UCameraValueInterpolator::BuildVector2dInterpolator() const
{
	return OnBuildVector2dInterpolator();
}

TUniquePtr<UE::Cameras::TCameraValueInterpolator<FVector3d>> UCameraValueInterpolator::BuildVector3dInterpolator() const
{
	return OnBuildVector3dInterpolator();
}

UE_DEFINE_CAMERA_VALUE_INTERPOLATOR_GENERIC(UPopValueInterpolator, UE::Cameras::TPopValueInterpolator)

