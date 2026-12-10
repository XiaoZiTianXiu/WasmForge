// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "MetaHumanConfigFactory.generated.h"


//////////////////////////////////////////////////////////////////////////
// UMetaHumanConfigFactory

UCLASS(hidecategories=Object)
class UMetaHumanConfigFactory
	: public UFactory
{
	GENERATED_BODY()

public:
	//~ UFactory Interface
	UMetaHumanConfigFactory();

	//~ Begin UFactory Interface
	virtual bool FactoryCanImport(const FString& InFilename) override;
	virtual UObject* FactoryCreateFile(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, const FString& InFilename, const TCHAR* InParms, FFeedbackContext* InWarn, bool& bOutOperationCanceled) override;
	//~ End UFactory Interface
};
