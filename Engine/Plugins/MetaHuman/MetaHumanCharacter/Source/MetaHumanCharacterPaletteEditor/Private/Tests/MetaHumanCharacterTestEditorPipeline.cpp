// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterTestEditorPipeline.h"

#if WITH_TESTS

#include "MetaHumanCharacterEditorPipelineSpecification.h"
#include "MetaHumanCollection.h"
#include "MetaHumanWardrobeItem.h"
#include "Tests/MetaHumanCharacterTestPipeline.h"

#include "AssetRegistry/AssetData.h"

namespace
{
bool bFailCollectionBuildForTest = false;
bool bDelayUnpackForTest = false;
UMetaHumanCollectionEditorPipeline::FOnUnpackComplete DelayedUnpackComplete;

void PopulateTestAssemblyParameters(FInstancedPropertyBag& Parameters)
{
	verify(Parameters.AddProperties({
		{ TEXT("Count"), EPropertyBagPropertyType::Int32 },
		{ TEXT("Scale"), EPropertyBagPropertyType::Float },
		{ TEXT("bEnabled"), EPropertyBagPropertyType::Bool },
		{ TEXT("Label"), EPropertyBagPropertyType::String }
	}) == EPropertyBagAlterationResult::Success);
	verify(Parameters.SetValueInt32(TEXT("Count"), 7) == EPropertyBagResult::Success);
	verify(Parameters.SetValueFloat(TEXT("Scale"), 0.25f) == EPropertyBagResult::Success);
	verify(Parameters.SetValueBool(TEXT("bEnabled"), false) == EPropertyBagResult::Success);
	verify(Parameters.SetValueString(TEXT("Label"), TEXT("Built defaults")) == EPropertyBagResult::Success);
}

const FMetaHumanCharacterTestBuildOutput* FindRootBuildOutput(const UMetaHumanCollection* Collection)
{
	if (!IsValid(Collection))
	{
		return nullptr;
	}
	const FMetaHumanPipelineBuiltData* Output = Collection->GetBuiltData().PaletteBuiltData.ItemBuiltData.View().Find(FMetaHumanPaletteItemPath());
	return Output ? Output->BuildOutput.GetPtr<FMetaHumanCharacterTestBuildOutput>() : nullptr;
}
}

UMetaHumanCharacterTestGeneratedAsset* UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(const UMetaHumanCollection* Collection)
{
	const FMetaHumanCharacterTestBuildOutput* BuildOutput = FindRootBuildOutput(Collection);
	return BuildOutput ? BuildOutput->GeneratedAsset.Get() : nullptr;
}

int32 UMetaHumanCharacterTestEditorPipeline::GetBuiltInputValue(const UMetaHumanCollection* Collection)
{
	const FMetaHumanCharacterTestBuildOutput* BuildOutput = FindRootBuildOutput(Collection);
	return BuildOutput ? BuildOutput->BuildInputValue : 0;
}

FGuid UMetaHumanCharacterTestEditorPipeline::GetBuildId(const UMetaHumanCollection* Collection)
{
	const FMetaHumanCharacterTestBuildOutput* BuildOutput = FindRootBuildOutput(Collection);
	return BuildOutput ? BuildOutput->BuildId : FGuid();
}

void UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(bool bInShouldFailBuild)
{
	bFailCollectionBuildForTest = bInShouldFailBuild;
}

void UMetaHumanCharacterTestEditorPipeline::SetShouldDelayUnpack(bool bInShouldDelayUnpack)
{
	bDelayUnpackForTest = bInShouldDelayUnpack;
}

void UMetaHumanCharacterTestEditorPipeline::CompleteDelayedUnpack(EMetaHumanBuildStatus Status)
{
	FOnUnpackComplete Callback = DelayedUnpackComplete;
	DelayedUnpackComplete.Unbind();
	Callback.ExecuteIfBound(Status);
}

void UMetaHumanCharacterTestEditorPipeline::UnpackCollectionAssets(
	TNotNull<const UMetaHumanCollection*> Collection,
	FMetaHumanCollectionBuiltData& CollectionBuiltData,
	const FOnUnpackComplete& OnComplete) const
{
	if (bDelayUnpackForTest)
	{
		DelayedUnpackComplete = OnComplete;
		return;
	}
	Super::UnpackCollectionAssets(Collection, CollectionBuiltData, OnComplete);
}

void UMetaHumanCharacterTestEditorPipeline::SetSpecification(UMetaHumanCharacterEditorPipelineSpecification* InSpecification)
{
	Specification = InSpecification;
}

void UMetaHumanCharacterTestEditorPipeline::SetPersistentSpecification(UMetaHumanCharacterEditorPipelineSpecification* InSpecification)
{
	PersistentSpecification = DuplicateObject<UMetaHumanCharacterEditorPipelineSpecification>(InSpecification, this);
}

void UMetaHumanCharacterTestEditorPipeline::BuildCollection(const FBuildCollectionParams& Params, const FOnBuildComplete& OnComplete) const
{
	if (bFailCollectionBuildForTest)
	{
		OnComplete.ExecuteIfBound(EMetaHumanBuildStatus::Failed, nullptr);
		return;
	}

	// Populate built data through the normal build callback rather than modifying collection internals.
	TSharedRef<FMetaHumanCollectionBuiltData> BuiltData = MakeShared<FMetaHumanCollectionBuiltData>();
	FMetaHumanPipelineBuiltDataCollectionEditor ItemBuiltData = BuiltData->PaletteBuiltData.ItemBuiltData.Edit();
	FMetaHumanPipelineBuiltData& CollectionOutput = ItemBuiltData.Add(FMetaHumanPaletteItemPath());
	FMetaHumanCharacterTestBuildOutput& RootBuildOutput = CollectionOutput.BuildOutput.InitializeAs<FMetaHumanCharacterTestBuildOutput>();
	const FMetaHumanStructTransportTestBuildInput* Input = Params.BuildInput.GetPtr<FMetaHumanStructTransportTestBuildInput>();
	RootBuildOutput.BuildInputValue = Input ? Input->BuildValue : 0;
	RootBuildOutput.BuildId = FGuid::NewGuid();
	if (bGenerateTestAsset)
	{
		RootBuildOutput.GeneratedAsset = NewObject<UMetaHumanCharacterTestGeneratedAsset>(
			Params.OuterForGeneratedAssets, NAME_None, RF_Public | RF_Transactional);
		CollectionOutput.Metadata.Emplace(RootBuildOutput.GeneratedAsset, TEXT("GeneratedTests"), TEXT("GeneratedTestAsset"));
	}
	if (bGenerateTestParameters || bGenerateTestAsset)
	{
		PopulateTestAssemblyParameters(CollectionOutput.AssemblyParameters);
	}

	for (const FMetaHumanCharacterPaletteItem& Item : Params.Collection->GetItems())
	{
		const FMetaHumanPaletteItemPath ItemPath(Item.GetItemKey());
		if (Params.SortedItemsToExclude.Contains(ItemPath))
		{
			continue;
		}

		FMetaHumanPipelineBuiltData& ItemOutput = ItemBuiltData.Add(ItemPath);
		ItemOutput.SlotName = Item.SlotName;
		ItemOutput.BuildOutput.InitializeAs<FMetaHumanCharacterTestBuildOutput>();
		if (bGenerateTestParameters || bGenerateTestAsset)
		{
			PopulateTestAssemblyParameters(ItemOutput.AssemblyParameters);
		}
	}

	OnComplete.ExecuteIfBound(EMetaHumanBuildStatus::Succeeded, BuiltData);
}

bool UMetaHumanCharacterTestEditorPipeline::CanBuild() const
{
	return true;
}

bool UMetaHumanCharacterTestEditorPipeline::ValidateCollection(TNotNull<UMetaHumanCollection*> Collection)
{
	if (bEditDuringValidation)
	{
		Modify();
		++EditingSafetyValue;
	}
	return Super::ValidateCollection(Collection);
}

bool UMetaHumanCharacterTestEditorPipeline::TryUnpackInstanceAssets(
	TNotNull<UMetaHumanInstance*> Instance,
	FInstancedStruct& AssemblyOutput,
	TArray<FMetaHumanGeneratedAssetMetadata>& AssemblyAssetMetadata,
	const FString& TargetFolder) const
{
	unimplemented();
	return false;
}

TNotNull<const UMetaHumanCharacterEditorPipelineSpecification*> UMetaHumanCharacterTestEditorPipeline::GetSpecification() const
{
	if (PersistentSpecification)
	{
		return PersistentSpecification.Get();
	}
	return Specification ? Specification.Get() : GetDefault<UMetaHumanCharacterEditorPipelineSpecification>();
}

TSubclassOf<AActor> UMetaHumanCharacterTestEditorPipeline::GetEditorActorClass() const
{
	unimplemented();
	return nullptr;
}

#endif // WITH_TESTS
