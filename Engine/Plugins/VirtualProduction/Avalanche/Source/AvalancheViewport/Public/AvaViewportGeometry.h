// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Box2D.h"
#include "Math/Vector2D.h"
#include "Math/IntPoint.h"

struct FAvaViewportGeometry
{
	FBox2f CameraBounds = FBox2f(FVector2f::ZeroVector, FVector2f::ZeroVector);
	FVector2f WidgetSize = FVector2f::ZeroVector;
	float WidgetDPIScale = 1.f;
	FIntPoint VirtualSize = FIntPoint::ZeroValue;
};
