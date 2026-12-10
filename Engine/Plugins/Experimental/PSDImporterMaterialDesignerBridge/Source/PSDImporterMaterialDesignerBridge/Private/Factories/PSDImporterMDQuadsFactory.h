// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "PSDImporterMDQuadsFactory.generated.h"

class APSDQuadActor;
class APSDQuadMeshActor;
class UPSDDocument;
class UWorld;

enum class EPSDImporterMaterialDesignerType : uint8
{
	Instance,
	Copy
};

UCLASS()
class UPSDImporterMDQuadsFactory : public UObject
{
	GENERATED_BODY()

public:
	virtual ~UPSDImporterMDQuadsFactory() override = default;

	APSDQuadActor* CreateQuadActor(UWorld& InWorld, UPSDDocument& InDocument) const;

	void CreateQuads(APSDQuadActor& InQuadActor, EPSDImporterMaterialDesignerType InType) const;

protected:
	APSDQuadMeshActor* CreateQuad(APSDQuadActor& InQuadActor, int32 InLayerIndex, EPSDImporterMaterialDesignerType InType) const;
};
