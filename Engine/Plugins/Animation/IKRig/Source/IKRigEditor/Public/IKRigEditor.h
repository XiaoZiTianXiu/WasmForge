// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

#define UE_API IKRIGEDITOR_API

class FIKRigEditor : public IModuleInterface
{
public:
	UE_API void StartupModule() override;
	UE_API void ShutdownModule() override;

private:
	TSharedPtr<class FAssetTypeActions_AnimationAssetRetarget> RetargetAnimationAssetAction;
	TSharedPtr<class FAssetTypeActions_IKRigDefinition> IKRigDefinitionAssetAction;
	TSharedPtr<class FAssetTypeActions_IKRetargeter> IKRetargeterAssetAction;

	TArray<FName> ClassesToUnregisterOnShutdown;

	TSharedPtr<class IPropertyTypeIdentifier> QualityTierTypeIdentifier;
};

DECLARE_LOG_CATEGORY_EXTERN(LogIKRigEditor, Warning, All);

#undef UE_API
