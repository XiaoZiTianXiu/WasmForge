// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveExpressionsDataAssetFactory.h"

#include "CurveExpressionsDataAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CurveExpressionsDataAssetFactory)

UCurveExpressionsDataAssetFactory::UCurveExpressionsDataAssetFactory()
{
	SupportedClass = UCurveExpressionsDataAsset::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UCurveExpressionsDataAssetFactory::FactoryCreateNew(
	UClass* InClass, 
	UObject* InParent, 
	FName InName,
	EObjectFlags InFlags, 
	UObject* InContext,
	FFeedbackContext* InWarn
	)
{
	return NewObject<UCurveExpressionsDataAsset>(InParent, InClass, InName, InFlags);
}
