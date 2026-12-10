// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PPMChainGraphFactoryNew.h"

#include "AssetTypeCategories.h"
#include "PPMChainGraph.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PPMChainGraphFactoryNew)


UPPMChainGraphFactoryNew::UPPMChainGraphFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UPPMChainGraph::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


UObject* UPPMChainGraphFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UPPMChainGraph>(InParent, InClass, InName, Flags);
}


uint32 UPPMChainGraphFactoryNew::GetMenuCategories() const
{
	return EAssetTypeCategories::Misc;
}


bool UPPMChainGraphFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}

