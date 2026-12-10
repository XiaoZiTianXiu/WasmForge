// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "PSDQuadsFactory.generated.h"

class APSDQuadActor;
class APSDQuadMeshActor;
class UPSDDocument;
class UWorld;

UCLASS()
class UPSDQuadsFactory : public UObject
{
	GENERATED_BODY()

public:
	virtual ~UPSDQuadsFactory() override = default;

	APSDQuadActor* CreateQuadActor(UWorld& InWorld, UPSDDocument& InDocument) const;

	void CreateQuads(APSDQuadActor& InQuadActor) const;

protected:
	APSDQuadMeshActor* CreateQuad(APSDQuadActor& InQuadActor, int32 InLayerIndex) const;
};
