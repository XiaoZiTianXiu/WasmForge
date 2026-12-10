// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryMaskReadComponent.h"

#include "Engine/CanvasRenderTarget2D.h"
#include "GeometryMaskCanvas.h"

void UGeometryMaskReadComponent::SetParameters(FGeometryMaskReadParameters& InParameters)
{
	Parameters = InParameters;
	TryResolveCanvas();
}

bool UGeometryMaskReadComponent::ForEachUsedCanvasName(TFunctionRef<bool(FName)> InFunc) const
{
	return InFunc(Parameters.CanvasName);
}

bool UGeometryMaskReadComponent::TryResolveCanvas()
{
	return TryResolveNamedCanvas(Parameters.CanvasName);
}
