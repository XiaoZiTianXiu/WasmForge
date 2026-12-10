// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "Module/UAFModuleInstanceComponent.h"

#include "UAFActorTransformComponent.generated.h"

struct FAnimNextModuleInstance;

// Holds the world transform of the system's host
USTRUCT()
struct FUAFActorTransformComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// Returns the host's world transform
	const FTransform& GetActorTransform() const
	{
		return ActorTransform;
	}

private:
	friend FAnimNextModuleInstance;

	void SetActorTransform(const FTransform& InActorTransform)
	{
		ActorTransform = InActorTransform;
	}

	FTransform ActorTransform = FTransform::Identity;
};
