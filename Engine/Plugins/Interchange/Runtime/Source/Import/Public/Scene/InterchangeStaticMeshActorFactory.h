// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Scene/InterchangeActorFactory.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "InterchangeStaticMeshActorFactory.generated.h"

#define UE_API INTERCHANGEIMPORT_API

class AActor;
class AStaticMeshActor;
class UStaticMeshComponent;
class UInterchangeActorFactoryNode;
class UInterchangeMeshActorFactoryNode;

UCLASS(MinimalAPI, BlueprintType)
class UInterchangeStaticMeshActorFactory : public UInterchangeActorFactory
{
	GENERATED_BODY()
public:

	//////////////////////////////////////////////////////////////////////////
	// Interchange factory base interface begin

	UE_API virtual UClass* GetFactoryClass() const override;

	UE_API virtual void SetupObject_GameThread(const FSetupObjectParams& Arguments) override;

	virtual UObject* ImportSceneObject_GameThread(const UInterchangeFactoryBase::FImportSceneObjectsParams& CreateSceneObjectsParams) override
	{
		// Cache the previous factory node on reimport
		PreviousFactoryNode = CreateSceneObjectsParams.bIsReimport ? CreateSceneObjectsParams.ReimportFactoryNode : nullptr;
		return Super::ImportSceneObject_GameThread(CreateSceneObjectsParams);
	}

	// Interchange factory base interface end
	//////////////////////////////////////////////////////////////////////////

protected:
	//////////////////////////////////////////////////////////////////////////
	// Interchange actor factory interface begin

	UE_API virtual UObject* ProcessActor(class AActor& SpawnedActor, const UInterchangeActorFactoryNode& FactoryNode, const UInterchangeBaseNodeContainer& NodeContainer, const FImportSceneObjectsParams& Params) override;


	UE_API virtual void ExecuteResetObjectProperties(const UInterchangeBaseNodeContainer* BaseNodeContainer, UInterchangeFactoryBaseNode* FactoryNode, UObject* ImportedObject) override;
	// Interchange actor factory interface end
	//////////////////////////////////////////////////////////////////////////

private:

	// Helper function to assign a static mesh to its component while checking for other settings like navigation bounds and material dependencies.
	void ApplyStaticMeshToComponent(const UInterchangeFactoryBaseNode* MeshNode, UStaticMeshComponent* StaticMeshComponent, const UInterchangeBaseNodeContainer& NodeContainer, const UInterchangeMeshActorFactoryNode* MeshFactoryNode);

	// Cache the previous factory node passed in the FImportSceneObjectsParams struct
	// PreviousFactoryNode will be used to respect requested reimport's strategy when updating material slots
	const UInterchangeFactoryBaseNode* PreviousFactoryNode = nullptr;
};


#undef UE_API
