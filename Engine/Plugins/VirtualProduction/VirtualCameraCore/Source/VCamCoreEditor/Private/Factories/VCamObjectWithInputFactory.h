// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "InputMappingContext.h"
#include "VCamObjectWithInputFactory.generated.h"

UCLASS(hidecategories = Object)
class UVCamObjectWithInputFactory : public UFactory
{
	GENERATED_BODY()
public:	
	// The parent class of the created blueprint
	UPROPERTY(EditAnywhere, Category="BlueprintVirtualSubjectFactory", meta=(AllowAbstract = "", BlueprintBaseOnly = ""))
	TSubclassOf<UObject> ParentClass;

	UPROPERTY(BlueprintReadWrite, Category = "VCam Modifier Factory")
	TObjectPtr<UInputMappingContext> InputMappingContext;

	UPROPERTY(BlueprintReadWrite, Category = "VCam Modifier Factory")
	int32 MappingPriority;

	// Begin UFactory Interface
	virtual bool ConfigureProperties() override;
	virtual TArray<FAssetCategoryPath> GetAssetMenuPathsForCategory(FName InCategory) const override;
	// End UFactory Interface
};