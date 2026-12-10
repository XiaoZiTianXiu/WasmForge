// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Module/UAFModuleInstanceComponent.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include "UAFIncomingPoseComponent.generated.h"

// Holds a system's incoming pose: the pose flowing in from the entry beneath it in the modifier stack (or the ref
// pose for the base entry). Distinct from a system's general variable inputs.
USTRUCT()
struct FUAFIncomingPoseComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// Get the incoming pose (the ref pose if nothing has been published yet).
	const FUAFValueBundle& GetIncomingPose() const
	{
		return IncomingPose;
	}

	// Publish the incoming pose.
	void SetIncomingPose(FUAFValueBundle&& InValue)
	{
		IncomingPose = MoveTemp(InValue);
	}

private:
	// The incoming pose value bundle. An empty (default) bundle is the ref pose.
	FUAFValueBundle IncomingPose;
};
