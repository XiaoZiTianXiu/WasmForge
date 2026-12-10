// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/RigVMEdGraph.h"
#include "AnimNextEdGraph.generated.h"

class UUAFRigVMAssetEditorData;

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
}

/**
  * Wraps UEdGraph which represents the node graph
  */
UCLASS(MinimalAPI)
class UAnimNextEdGraph : public URigVMEdGraph
{
	GENERATED_BODY()

	friend class UUAFSystem_EditorData;
	friend class UUAFRigVMAssetEditorData;

	// UObject interface
	virtual void PostLoad() override;

	// URigVMEdGraph interface
	virtual FRigVMClient* GetRigVMClient() const override;
	
	void Initialize(UUAFRigVMAssetEditorData* InEditorData);
};