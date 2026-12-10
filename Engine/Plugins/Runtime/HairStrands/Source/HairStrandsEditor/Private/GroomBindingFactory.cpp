// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GroomBindingFactory.h"
#include "GroomBindingAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GroomBindingFactory)

UGroomBindingFactory::UGroomBindingFactory()
{
	SupportedClass = UGroomBindingAsset::StaticClass();

	bCreateNew = true;
	bEditAfterNew = true;
	bText = false;
	bEditorImport = true;
}

UObject* UGroomBindingFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UGroomBindingAsset* GroomBinding = NewObject<UGroomBindingAsset>(InParent, InName, Flags | RF_Transactional);
	GroomBinding->SetGroom(nullptr);
	GroomBinding->SetTargetSkeletalMesh(nullptr);
	GroomBinding->SetSourceSkeletalMesh(nullptr);
	GroomBinding->SetNumInterpolationPoints(100);
	GroomBinding->SetMatchingSection(0);

	return GroomBinding;
}
