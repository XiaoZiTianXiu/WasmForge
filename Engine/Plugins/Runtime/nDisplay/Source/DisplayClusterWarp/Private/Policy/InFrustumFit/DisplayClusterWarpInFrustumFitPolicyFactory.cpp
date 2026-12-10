// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Policy/InFrustumFit/DisplayClusterWarpInFrustumFitPolicyFactory.h"
#include "Policy/InFrustumFit/DisplayClusterWarpInFrustumFitPolicy.h"

#include "DisplayClusterWarpStrings.h"
#include "DisplayClusterWarpLog.h"

//////////////////////////////////////////////////////////////////////////////////////////////
// FDisplayClusterWarpCameraFitPolicyFactory
//////////////////////////////////////////////////////////////////////////////////////////////
TSharedPtr<IDisplayClusterWarpPolicy, ESPMode::ThreadSafe> FDisplayClusterWarpInFrustumFitPolicyFactory::Create(const FString& InWarpPolicyType, const FString& InWarpPolicyName)
{
	TSharedPtr<IDisplayClusterWarpPolicy, ESPMode::ThreadSafe> Result;

	if (InWarpPolicyType == UE::DisplayClusterWarpStrings::warp::InFrustumFit)
	{
		Result = MakeShared<FDisplayClusterWarpInFrustumFitPolicy, ESPMode::ThreadSafe>(InWarpPolicyName);
	}

	if (Result.IsValid())
	{
		UE_LOGF(LogDisplayClusterWarpInFrustumFitPolicy, Verbose, "Instantiating warp policy <%ls> id='%ls'", *InWarpPolicyType, *InWarpPolicyName);
	}

	return  Result;
}
