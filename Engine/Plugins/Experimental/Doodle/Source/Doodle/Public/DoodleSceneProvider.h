// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "DoodleSceneProvider.generated.h"

namespace UE::Doodle
{

class UDoodleSceneObject;

UINTERFACE(MinimalAPI)
class UDoodleSceneObjectProvider : public UInterface
{
	GENERATED_BODY()
};

class IDoodleSceneObjectProvider
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FText GetSceneDisplayName() const = 0;
#endif // WITH_EDITOR

	virtual UDoodleSceneObject* GetSceneObject() const = 0;
};

} // UE::Doodle
