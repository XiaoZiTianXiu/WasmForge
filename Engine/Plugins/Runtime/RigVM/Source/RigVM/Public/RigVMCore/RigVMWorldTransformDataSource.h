// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "RigVMWorldTransformDataSource.generated.h"

/** Data source holding a RigVM host's world-space transform. Registered under URigVMWorldTransformDataSource::Key; consumed by UControlRig::Execute and the UAF graph runners. */
UCLASS(MinimalAPI)
class URigVMWorldTransformDataSource : public UObject
{
	GENERATED_BODY()

public:
	/** Data source registry key for this type. */
	static RIGVM_API const FName Key;

	const FTransform& GetWorldTransform() const { return WorldTransform; }
	void SetWorldTransform(const FTransform& InWorldTransform) { WorldTransform = InWorldTransform; }

private:
	UPROPERTY(Transient)
	FTransform WorldTransform = FTransform::Identity;
};
