// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaOutputSynchronizationPolicyRivermaxFactory.h"

#include "AssetTypeCategories.h"

#include "MediaOutputSynchronizationPolicyRivermax.h"


/**
 * UMediaOutputSynchronizationPolicyRivermax
 */
UMediaOutputSynchronizationPolicyRivermaxFactory::UMediaOutputSynchronizationPolicyRivermaxFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UMediaOutputSynchronizationPolicyRivermax::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UMediaOutputSynchronizationPolicyRivermaxFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UMediaOutputSynchronizationPolicyRivermax>(InParent, InClass, InName, Flags);
}

uint32 UMediaOutputSynchronizationPolicyRivermaxFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::None;
}

bool UMediaOutputSynchronizationPolicyRivermaxFactory::ShouldShowInNewMenu() const
{
	return true;
}
