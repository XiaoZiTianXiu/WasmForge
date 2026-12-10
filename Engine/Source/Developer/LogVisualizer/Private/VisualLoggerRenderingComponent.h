// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Debug/DebugDrawComponent.h"
#include "VisualLoggerRenderingComponent.generated.h"

/**
 *	Primitive component used to draw visual logger data on level
 */
UCLASS(ClassGroup = Debug)
class UVisualLoggerRenderingComponent : public UDebugDrawComponent
{
public:
	GENERATED_UCLASS_BODY()

	virtual FDebugRenderSceneProxy* CreateDebugSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform &LocalToWorld) const override;

	// Allows to override the far clipping distance for all the log elements by this actor :
	void SetFarClippingDistance(double Distance);
	double GetFarClippingDistance() const { return FarClippingDistance; }

protected:
	double FarClippingDistance = 0.0;
};
