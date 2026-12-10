// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProcessors/BlueprintAssetProcessor.h"

#include "AssetProcessors/AssetProcessorUtils.h"

#include "AssetRegistry/AssetData.h"
#include "Blueprint/BlueprintSupport.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"

namespace UE::SemanticSearch::Private
{

UClass& FBlueprintProcessor::GetSupportedClass() const
{
	return *UBlueprint::StaticClass();
}

bool FBlueprintProcessor::SupportDerivedClasses() const
{
	return true;
}

TSharedPtr<FJsonObject> FBlueprintProcessor::GetMetadata(const TSharedRef<const FAssetData>& InAsset) const
{
	TSharedPtr<FJsonObject> Metadata = MakeShared<FJsonObject>();

	SetMetadata(Metadata, InAsset, FBlueprintTags::ParentClassPath, TEXTVIEW("Parent Class"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::NativeParentClassPath, TEXTVIEW("Native Parent Class"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::BlueprintType, TEXTVIEW("Blueprint Type"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::BlueprintDescription, TEXTVIEW("Description"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::BlueprintCategory, TEXTVIEW("Category"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::IsDataOnly, TEXTVIEW("Is Data Only"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::NumReplicatedProperties, TEXTVIEW("Replicated Properties"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::NumNativeComponents, TEXTVIEW("Native Components"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::NumBlueprintComponents, TEXTVIEW("Blueprint Components"));
	SetMetadata(Metadata, InAsset, FBlueprintTags::ImplementedInterfaces, TEXTVIEW("Implemented Interfaces"));

	return Metadata;
}

void FBlueprintProcessor::PrepareAssetForSlowPathRender(UObject* Asset) const
{
	// FAssetCompilingManager does not drive Blueprint compilation; without this an uncompiled BP
	// renders as a generic placeholder when we ask the thumbnail tool to draw it.
	if (UBlueprint* Blueprint = Cast<UBlueprint>(Asset))
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	}
}

bool FBlueprintProcessor::CanLoadAsset(const FAssetData& InAsset, FString& OutError) const
{
	if (!IAssetProcessor::CanLoadAsset(InAsset, OutError))
	{
		return false;
	}

	UClass* ParentClass = UBlueprint::GetBlueprintParentClassFromAssetTags(InAsset);
	if (!ParentClass)
	{
		FString ParentClassName;
		if (!InAsset.GetTagValue(FBlueprintTags::NativeParentClassPath, ParentClassName))
		{
			InAsset.GetTagValue(FBlueprintTags::ParentClassPath, ParentClassName);
		}
		OutError = FString::Printf(
			TEXT("Slow path: Blueprint %s rejected — parent class %s could not be resolved (plugin module likely not loaded)"),
			*InAsset.GetObjectPathString(),
			ParentClassName.IsEmpty() ? TEXT("(unknown)") : *ParentClassName);
		return false;
	}
	return true;
}

}
