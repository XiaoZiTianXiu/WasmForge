// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HitProxies.h"
#include "UObject/NameTypes.h"

struct HIKRigEditorBoneProxy : public HHitProxy
{
	DECLARE_HIT_PROXY();

	FName BoneName;

	HIKRigEditorBoneProxy(const FName& InBoneName);

	virtual EMouseCursor::Type GetMouseCursor() override;
	virtual bool AlwaysAllowsTranslucentPrimitives() const override;
};

struct HIKRigEditorGoalProxy : public HHitProxy
{
	DECLARE_HIT_PROXY();

	FName GoalName;
	
	HIKRigEditorGoalProxy(const FName& InGoalName);

	virtual EMouseCursor::Type GetMouseCursor() override;
	virtual bool AlwaysAllowsTranslucentPrimitives() const override;
};