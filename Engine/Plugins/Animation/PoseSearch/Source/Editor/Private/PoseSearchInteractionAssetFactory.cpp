// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchInteractionAssetFactory.h"
#include "PoseSearch/PoseSearchInteractionAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PoseSearchInteractionAssetFactory)

#define LOCTEXT_NAMESPACE "PoseSearchInteractionAssetFactory"

UPoseSearchInteractionAssetFactory::UPoseSearchInteractionAssetFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UPoseSearchInteractionAsset::StaticClass();
}

UObject* UPoseSearchInteractionAssetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UPoseSearchInteractionAsset>(InParent, Class, Name, Flags);
}

FString UPoseSearchInteractionAssetFactory::GetDefaultNewAssetName() const
{
	return FString(TEXT("NewPoseSearchInteractionAsset"));
}

#undef LOCTEXT_NAMESPACE
