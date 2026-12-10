// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "ActorFactories/ActorFactoryStaticMesh.h"
#include "ActorFactoryBasicShape.generated.h"

class AActor;
struct FAssetData;

UCLASS(MinimalAPI,config=Editor)
class UActorFactoryBasicShape : public UActorFactoryStaticMesh
{
	GENERATED_UCLASS_BODY()

	virtual bool CanCreateActorFrom( const FAssetData& AssetData, FText& OutErrorMsg ) override;
	virtual void PostSpawnActor(UObject* Asset, AActor* NewActor) override;

	UNREALED_API static const FSoftObjectPath BasicCube;
	UNREALED_API static const FSoftObjectPath BasicSphere;
	UNREALED_API static const FSoftObjectPath BasicCylinder;
	UNREALED_API static const FSoftObjectPath BasicCone;
	UNREALED_API static const FSoftObjectPath BasicPlane;
};
