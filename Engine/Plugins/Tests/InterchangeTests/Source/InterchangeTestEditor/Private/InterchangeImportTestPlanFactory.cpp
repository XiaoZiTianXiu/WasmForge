// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeImportTestPlanFactory.h"
#include "InterchangeImportTestPlan.h"
#include "AssetTypeCategories.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeImportTestPlanFactory)

#define LOCTEXT_NAMESPACE "InterchangeImportTestPlanFactory"


UInterchangeImportTestPlanFactory::UInterchangeImportTestPlanFactory()
{
	bCreateNew = true;
	bEditAfterNew = false;
	bEditorImport = false;
	SupportedClass = UInterchangeImportTestPlan::StaticClass();
}


UObject* UInterchangeImportTestPlanFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* Context, FFeedbackContext* Warn)
{
	UInterchangeImportTestPlan* TestPlan = NewObject<UInterchangeImportTestPlan>(InParent, SupportedClass, InName, InFlags | RF_Transactional);
	return TestPlan;
}


FText UInterchangeImportTestPlanFactory::GetDisplayName() const
{
	return LOCTEXT("MenuEntry", "Interchange Import Test Plan");
}


#undef LOCTEXT_NAMESPACE

