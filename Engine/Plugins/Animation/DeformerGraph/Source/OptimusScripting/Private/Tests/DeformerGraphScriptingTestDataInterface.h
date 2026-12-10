// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SkinnedMeshComponent.h"
#include "OptimusComputeDataInterface.h"

#include "DeformerGraphScriptingTestDataInterface.generated.h"

class USkeletalMesh;

/**
 * A data interface with an asset setting, which no engine data interface has, for the tests of the asset reference
 * checks of SetDataInterfaceSetting. Hidden from the node palette.
 */
UCLASS(Hidden)
class UDeformerGraphScriptingTestDataInterface :
	public UOptimusComputeDataInterface
{
	GENERATED_BODY()

public:
	// UOptimusComputeDataInterface overrides
	FString GetDisplayName() const override
	{
		return TEXT("Deformer Graph Scripting Test");
	}
	TArray<FOptimusCDIPinDefinition> GetPinDefinitions() const override
	{
		return {};
	}
	TSubclassOf<UActorComponent> GetRequiredComponentClass() const override
	{
		return USkinnedMeshComponent::StaticClass();
	}

	// UComputeDataInterface overrides
	TCHAR const* GetClassName() const override
	{
		return TEXT("DeformerGraphScriptingTest");
	}

	UPROPERTY(EditAnywhere, Category = Test)
	TObjectPtr<USkeletalMesh> Mesh;
};
