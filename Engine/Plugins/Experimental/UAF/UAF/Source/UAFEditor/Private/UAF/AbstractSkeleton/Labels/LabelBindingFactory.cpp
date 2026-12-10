// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Labels/LabelBindingFactory.h"

#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UObject/Package.h"

UAbstractSkeletonLabelBindingFactory::UAbstractSkeletonLabelBindingFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UAbstractSkeletonLabelBinding::StaticClass();
}

bool UAbstractSkeletonLabelBindingFactory::ConfigureProperties()
{
	return true;
}

UObject* UAbstractSkeletonLabelBindingFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn, FName CallingContext)
{
	EObjectFlags FlagsToUse = Flags | RF_Public | RF_Standalone | RF_Transactional | RF_LoadCompleted;
	if (InParent == GetTransientPackage())
	{
		FlagsToUse &= ~RF_Standalone;
	}

	TObjectPtr<UAbstractSkeletonLabelBinding> NewLabelBinding = NewObject<UAbstractSkeletonLabelBinding>(InParent, Class, Name, FlagsToUse);

	return NewLabelBinding;
}
