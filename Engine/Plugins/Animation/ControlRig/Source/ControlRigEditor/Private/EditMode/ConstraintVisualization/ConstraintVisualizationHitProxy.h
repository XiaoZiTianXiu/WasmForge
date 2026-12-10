// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConstraintsManager.h"
#include "HitProxies.h"
#include "UObject/WeakObjectPtr.h"

/** Tags a drawn constraint visualization so a click on it can be routed back to the constraint. */
struct HConstraintVisualizationProxy : public HHitProxy
{
	DECLARE_HIT_PROXY()

	TWeakObjectPtr<UTickableConstraint> Constraint;

	HConstraintVisualizationProxy()
		: HHitProxy(HPP_Foreground)
	{}

	explicit HConstraintVisualizationProxy(UTickableConstraint* InConstraint)
		: HHitProxy(HPP_Foreground)
		, Constraint(InConstraint)
	{}
};