// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataflowRendering/DataflowRenderableTypeSettings.h"
#include "Debug/DebugDrawComponent.h"
#include "Curves/LinearColorRamp.h"
#include "UObject/ObjectPtr.h"

#include "DataflowDebugMeshComponent.generated.h"

UCLASS(MinimalAPI, Hidden)
class UDataflowDebugMeshComponent : public UDebugDrawComponent
{
	GENERATED_BODY()

public:
	using FText3d = FDebugRenderSceneProxy::FText3d;
	using FLine = FDebugRenderSceneProxy::FDebugLine;

	TArray<FText3d> IDs;
	TArray<FLine> Normals;

private:
	virtual FDebugRenderSceneProxy* CreateDebugSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};
