// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchNormalizationSetFactory.h"
#include "PoseSearch/PoseSearchNormalizationSet.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PoseSearchNormalizationSetFactory)

#define LOCTEXT_NAMESPACE "PoseSearchNormalizationSetFactory"

UPoseSearchNormalizationSetFactory::UPoseSearchNormalizationSetFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UPoseSearchNormalizationSet::StaticClass();
}

UObject* UPoseSearchNormalizationSetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UPoseSearchNormalizationSet>(InParent, Class, Name, Flags);
}

FString UPoseSearchNormalizationSetFactory::GetDefaultNewAssetName() const
{
	return FString(TEXT("NewPoseSearchNormalizationSet"));
}

#undef LOCTEXT_NAMESPACE
