// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "Templates/SubclassOf.h"
#include "SceneStateBlueprintFactory.generated.h"

class UEdGraph;
class USceneStateBlueprint;
class USceneStateObject;
class USceneStateSchema;

UCLASS(MinimalAPI)
class USceneStateBlueprintFactory : public UFactory
{
	GENERATED_BODY()

public:
	USceneStateBlueprintFactory();

	static UEdGraph* AddStateMachine(USceneStateBlueprint* InBlueprint);

	//~ Begin UFactory
	virtual FText GetDisplayName() const override;
	virtual FString GetDefaultNewAssetName() const override;
	virtual uint32 GetMenuCategories() const override;
	virtual bool ConfigureProperties() override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn) override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn, FName InCallingContext) override;
	//~ End UFactory

	/** Scene state schema to use*/
	UPROPERTY()
	TSubclassOf<USceneStateSchema> SchemaClass;

	UPROPERTY()
	TSubclassOf<USceneStateObject> ParentClass;
};
