// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/UAFModuleInstanceComponent.h"

#include "UAFMeshTransformComponent.generated.h"

class URigVMWorldTransformDataSource;

#define UE_API UAF_API

// Holds the world transform of the mesh the system animates
USTRUCT()
struct FUAFMeshTransformComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// Writes the value directly. Hosts should prefer FSystemReference::SetMeshTransform, which is safe from any thread.
	UE_API void SetMeshTransform(const FTransform& InMeshTransform);
	const FTransform& GetMeshTransform() const { return MeshTransform; }

	/** Returns true once a host has set the mesh transform. */
	bool HasMeshTransform() const { return bHasMeshTransform; }

	// Lazily allocates a data source mirroring MeshTransform.
	UE_API URigVMWorldTransformDataSource* GetWorldTransformDataSource();

private:
	UPROPERTY(Transient)
	FTransform MeshTransform = FTransform::Identity;

	UPROPERTY(Transient)
	bool bHasMeshTransform = false;

	UPROPERTY(Transient)
	TObjectPtr<URigVMWorldTransformDataSource> WorldTransformDataSource = nullptr;
};

#undef UE_API
