// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HitProxies.h"
#include "IKRetargetAnimInstanceProxy.h"

// allow bone selection to edit retarget pose
struct HIKRetargetEditorBoneProxy : public HHitProxy
{
	DECLARE_HIT_PROXY();

	FName BoneName;
	int32 BoneIndex;
	ERetargetSourceOrTarget SourceOrTarget;
	
	HIKRetargetEditorBoneProxy(
		const FName& InBoneName,
		const int32 InBoneIndex,
		ERetargetSourceOrTarget InSourceOrTarget)
		: HHitProxy(HPP_World),
		BoneName(InBoneName),
		BoneIndex(InBoneIndex),
		SourceOrTarget(InSourceOrTarget){}

	virtual EMouseCursor::Type GetMouseCursor()
	{
		return EMouseCursor::Crosshairs;
	}

	virtual bool AlwaysAllowsTranslucentPrimitives() const override
	{
		return true;
	}
};