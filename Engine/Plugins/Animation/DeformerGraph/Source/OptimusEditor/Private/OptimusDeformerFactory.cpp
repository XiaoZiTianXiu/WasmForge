// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusDeformerFactory.h"

#include "AssetTypeCategories.h"
#include "OptimusComponentSource.h"
#include "OptimusDeformer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OptimusDeformerFactory)


UOptimusDeformerFactory::UOptimusDeformerFactory()
{
	SupportedClass = UOptimusDeformer::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UOptimusDeformerFactory::FactoryCreateNew(
	UClass* InClass, 
	UObject* InParent, 
	FName InName, 
	EObjectFlags InFlags, 
	UObject* InContext, 
	FFeedbackContext* OutWarn
	)
{
	UOptimusDeformer* Deformer = NewObject<UOptimusDeformer>(InParent, InClass, InName, InFlags);
	
	// Create a default primary binding.
	Deformer->AddComponentBinding(nullptr, UOptimusComponentSourceBinding::GetPrimaryBindingName());

	return Deformer;
}


uint32 UOptimusDeformerFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Animation;
}


bool UOptimusDeformerFactory::ShouldShowInNewMenu() const
{
	return true;
}
