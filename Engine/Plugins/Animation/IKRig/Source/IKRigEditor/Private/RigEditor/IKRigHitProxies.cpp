// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigEditor/IKRigHitProxies.h"
#include "GenericPlatform/ICursor.h"

IMPLEMENT_HIT_PROXY(HIKRigEditorBoneProxy,HHitProxy);
IMPLEMENT_HIT_PROXY(HIKRigEditorGoalProxy,HHitProxy);

HIKRigEditorBoneProxy::HIKRigEditorBoneProxy(const FName& InBoneName)
	: HHitProxy(HPP_World)
	, BoneName(InBoneName)
{
}

EMouseCursor::Type HIKRigEditorBoneProxy::GetMouseCursor()
{
	return EMouseCursor::Crosshairs;
}

bool HIKRigEditorBoneProxy::AlwaysAllowsTranslucentPrimitives() const
{
	return true;
}

HIKRigEditorGoalProxy::HIKRigEditorGoalProxy(const FName& InGoalName)
	: HHitProxy(HPP_World)
	, GoalName(InGoalName)
{
}

EMouseCursor::Type HIKRigEditorGoalProxy::GetMouseCursor()
{
	return EMouseCursor::Crosshairs;
}

bool HIKRigEditorGoalProxy::AlwaysAllowsTranslucentPrimitives() const
{
	return true;
}

