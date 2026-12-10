// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Policy/DisplayClusterWarpPolicyBase.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Projection/IDisplayClusterProjectionPolicy.h"

#include "Components/DisplayClusterCameraComponent.h"

#include "Containers/DisplayClusterWarpEye.h"

#include "DisplayClusterWarpLog.h"

//////////////////////////////////////////////////////////////////////////////////////////////
// FDisplayClusterWarpPolicyBase
//////////////////////////////////////////////////////////////////////////////////////////////
FDisplayClusterWarpPolicyBase::FDisplayClusterWarpPolicyBase(const FString& InType, const FString& InWarpPolicyName)
	: PolicyInstanceId(FString::Printf(TEXT("WarpPolicy_%s_%s"), *InType, *InWarpPolicyName))
{ }
