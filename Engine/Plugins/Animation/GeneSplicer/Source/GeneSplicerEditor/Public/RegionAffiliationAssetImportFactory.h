// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Factories/Factory.h"
#include "RegionAffiliationReader.h"
#include "RegionAffiliationAssetImportFactory.generated.h"


UCLASS()
class GENESPLICEREDITOR_API URegionAffiliationAssetImportFactory: public UFactory
{ 
	GENERATED_BODY()

public:
	URegionAffiliationAssetImportFactory();
	/** UFactory interface */
	virtual UObject* FactoryCreateFile(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, const FString& Filename, const TCHAR* Parms, FFeedbackContext* Warn, bool& bOutOperationCanceled) override;
	virtual bool FactoryCanImport(const FString& Filename) override;
	virtual void CleanUp() override {};
};
