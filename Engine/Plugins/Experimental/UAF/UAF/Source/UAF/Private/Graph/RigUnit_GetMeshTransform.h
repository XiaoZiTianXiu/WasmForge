// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/RigUnit_AnimNextBase.h"

#include "RigUnit_GetMeshTransform.generated.h"

// Gets the world transform of the bound mesh from FUAFMeshTransformComponent.
USTRUCT(meta=(DisplayName="Get Mesh Transform", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Mesh, Component, Skeletal, Transform", RequiredComponents="UAFMeshTransformComponent"))
struct FRigUnit_GetMeshTransform : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	void Execute();

	virtual FString GetUnitSubTitle() const { return TEXT("Mesh"); };

	// The world transform of the bound mesh
	UPROPERTY(EditAnywhere, Category = "Graph", meta = (Output))
	FTransform Transform = FTransform::Identity;
};
