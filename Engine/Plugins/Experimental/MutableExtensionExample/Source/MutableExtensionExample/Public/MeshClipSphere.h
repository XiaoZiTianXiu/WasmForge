// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/External/Operation.h"

#include "MeshClipSphere.generated.h"


USTRUCT(DisplayName = "Mesh Clip With Sphere")
struct FMeshClipSphere : public UE::Mutable::FExternalOperation
{
	GENERATED_BODY()
	
	virtual ~FMeshClipSphere() override = default;
	virtual TArray<TPair<FText, const UScriptStruct*>> GetInputs() const override;
	virtual TPair<FText, const UScriptStruct*> GetOutput() const override;
	virtual void Evaluate(UE::Mutable::FContext& Context) const override;

	const static FText TextInputMesh;

	const static FText TextInputPrimitiveSphere;
};