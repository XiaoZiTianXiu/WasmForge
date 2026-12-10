// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterTestPipeline.h"

#if WITH_TESTS

#include "MetaHumanCollectionEditorPipeline.h"
#include "MetaHumanCharacterPipelineSpecification.h"
#include "MetaHumanCollection.h"
#include "MetaHumanInstance.h"

void AMetaHumanCharacterTestActor::SetMetaHumanInstance_Implementation(UMetaHumanInstance* InMetaHumanInstance)
{
	MetaHumanInstance = InMetaHumanInstance;
	if (MetaHumanInstance)
	{
		// Use the normal Instance path on every assignment, reassembling only when necessary.
		static_cast<void>(MetaHumanInstance->GetAssemblyOutput());
	}
}

UMetaHumanInstance* AMetaHumanCharacterTestActor::GetMetaHumanInstance_Implementation() const
{
	return MetaHumanInstance;
}

UMetaHumanCharacterTestItemPipeline::UMetaHumanCharacterTestItemPipeline()
{
	Specification = CreateDefaultSubobject<UMetaHumanCharacterPipelineSpecification>(TEXT("Specification"));
	Specification->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Specification->AssemblyOutputStruct = FMetaHumanCharacterTestItemAssemblyOutput::StaticStruct();
}

#if WITH_EDITOR
void UMetaHumanCharacterTestItemPipeline::SetDefaultEditorPipeline()
{
	// The collection test fixture supplies built data without an item editor pipeline.
}

const UMetaHumanItemEditorPipeline* UMetaHumanCharacterTestItemPipeline::GetEditorPipeline() const
{
	return nullptr;
}
#endif // WITH_EDITOR

TNotNull<const UMetaHumanCharacterPipelineSpecification*> UMetaHumanCharacterTestItemPipeline::GetSpecification() const
{
	return Specification;
}

void UMetaHumanCharacterTestItemPipeline::AssembleItem(const FAssembleItemParams& Params, const FOnAssemblyComplete& OnComplete) const
{
	unimplemented();
}

void UMetaHumanCharacterTestItemPipeline::SetPostAssemblyParameters(const FSetPostAssemblyParametersParams& Params, FInstancedStruct& InOutItemAssemblyOutput) const
{
	FMetaHumanCharacterTestItemAssemblyOutput& Output = InOutItemAssemblyOutput.GetMutable<FMetaHumanCharacterTestItemAssemblyOutput>();
	Output.Parameters.CopyMatchingValuesByName(Params.ModifiedPostAssemblyParameters);
}

void UMetaHumanCharacterTestPipeline::SetSpecification(UMetaHumanCharacterPipelineSpecification* InSpecification)
{
	Specification = InSpecification;
}

void UMetaHumanCharacterTestPipeline::SetPersistentSpecification(UMetaHumanCharacterPipelineSpecification* InSpecification)
{
	PersistentSpecification = DuplicateObject<UMetaHumanCharacterPipelineSpecification>(InSpecification, this);
}

#if WITH_EDITOR
void UMetaHumanCharacterTestPipeline::SetDefaultEditorPipeline()
{
	EditorPipeline = nullptr;

	const TSoftClassPtr<UMetaHumanCollectionEditorPipeline> SoftEditorPipelineClass(FSoftObjectPath(TEXT("/Script/MetaHumanCharacterPaletteEditor.MetaHumanCharacterTestEditorPipeline")));
	const TSubclassOf<UMetaHumanCollectionEditorPipeline> EditorPipelineClass(SoftEditorPipelineClass.Get());
	if (EditorPipelineClass)
	{
		EditorPipeline = NewObject<UMetaHumanCollectionEditorPipeline>(this, EditorPipelineClass);
	}
}

const UMetaHumanCollectionEditorPipeline* UMetaHumanCharacterTestPipeline::GetEditorPipeline() const
{
	return EditorPipeline;
}

UMetaHumanCollectionEditorPipeline* UMetaHumanCharacterTestPipeline::GetMutableEditorPipeline()
{
	return EditorPipeline;
}

#endif // WITH_EDITOR

TNotNull<const UMetaHumanCharacterPipelineSpecification*> UMetaHumanCharacterTestPipeline::GetSpecification() const
{
	return PersistentSpecification ? PersistentSpecification.Get() : Specification.Get();
}

FGuid UMetaHumanCharacterTestPipeline::GetAssemblyId(const UMetaHumanInstance* Instance)
{
	if (!Instance)
	{
		return FGuid();
	}
	const FMetaHumanCharacterTestAssemblyOutput* Output = Instance->GetExistingAssemblyOutput().GetPtr<FMetaHumanCharacterTestAssemblyOutput>();
	return Output ? Output->AssemblyId : FGuid();
}

void UMetaHumanCharacterTestPipeline::AssembleCollection(const FAssembleCollectionParams& Params, const FOnAssemblyComplete& OnComplete) const
{
	if (!bGenerateTestAssembly)
	{
		// Preserve the failed/mock assembly used by existing presentation regressions.
		OnComplete.ExecuteIfBound(FMetaHumanAssemblyOutput());
		return;
	}

	const FMetaHumanCollectionBuiltData& BuiltData = Params.Collection->GetBuiltData();
	const UMetaHumanCharacterPipelineSpecification* PipelineSpecification = GetSpecification();
	const FMetaHumanPipelineBuiltData* CollectionBuiltData = BuiltData.PaletteBuiltData.ItemBuiltData.View().Find(FMetaHumanPaletteItemPath::Collection);
	if (!BuiltData.IsValid()
		|| !PipelineSpecification
		|| PipelineSpecification->BuildOutputStruct != FMetaHumanCharacterTestBuildOutput::StaticStruct()
		|| PipelineSpecification->AssemblyOutputStruct != FMetaHumanCharacterTestAssemblyOutput::StaticStruct()
		|| !CollectionBuiltData
		|| !CollectionBuiltData->BuildOutput.GetPtr<FMetaHumanCharacterTestBuildOutput>())
	{
		OnComplete.ExecuteIfBound(FMetaHumanAssemblyOutput());
		return;
	}

	FMetaHumanAssemblyOutput AssemblyOutput;
	FMetaHumanCharacterTestAssemblyOutput& Output = AssemblyOutput.PipelineAssemblyOutput.InitializeAs<FMetaHumanCharacterTestAssemblyOutput>();
	Output.CollectionParameters = CollectionBuiltData->AssemblyParameters;
	if (const FInstancedPropertyBag* Overrides = Params.AssemblyParameters.Find(FMetaHumanPaletteItemPath::Collection))
	{
		Output.CollectionParameters.CopyMatchingValuesByName(*Overrides);
	}

	// The fixture consumes real built data and root selections, never manufactures built items.
	for (const FMetaHumanPipelineSlotSelectionData& SelectionData : Params.SlotSelections)
	{
		const FMetaHumanPipelineSlotSelection& Selection = SelectionData.Selection;
		const FMetaHumanPaletteItemPath ItemPath = Selection.GetSelectedItemPath();
		const FMetaHumanCharacterPipelineSlot* Slot = PipelineSpecification->Slots.Find(Selection.SlotName);
		const FMetaHumanPipelineBuiltData* ItemBuiltData = BuiltData.PaletteBuiltData.ItemBuiltData.View().Find(ItemPath);
		const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
		FMetaHumanCharacterPaletteItem Item;
		if (!Selection.ParentItemPath.IsEmpty()
			|| Selection.SelectedItem.IsNull()
			|| !Slot
			|| Slot->IsVirtual()
			|| Slot->BuildOutputStruct != FMetaHumanCharacterTestBuildOutput::StaticStruct()
			|| Slot->AssemblyOutputStruct != FMetaHumanCharacterTestItemAssemblyOutput::StaticStruct()
			|| !ItemBuiltData
			|| !ItemBuiltData->BuildOutput.GetPtr<FMetaHumanCharacterTestBuildOutput>()
			|| ItemBuiltData->SlotName != Selection.SlotName
			|| !Params.Collection->TryResolveItem(ItemPath, ContainingPalette, Item)
			|| Item.SlotName != Selection.SlotName)
		{
			OnComplete.ExecuteIfBound(FMetaHumanAssemblyOutput());
			return;
		}

		for (const FMetaHumanPipelineSlotSelection& ExistingSelection : Output.SlotSelections)
		{
			if (ExistingSelection == Selection
				|| (!Slot->bAllowsMultipleSelection && ExistingSelection.SlotName == Selection.SlotName))
			{
				OnComplete.ExecuteIfBound(FMetaHumanAssemblyOutput());
				return;
			}
		}

		FMetaHumanCharacterTestItemAssemblyOutput& ItemOutput = Output.Items.AddDefaulted_GetRef();
		ItemOutput.Parameters = ItemBuiltData->AssemblyParameters;
		if (const FInstancedPropertyBag* Overrides = Params.AssemblyParameters.Find(ItemPath))
		{
			ItemOutput.Parameters.CopyMatchingValuesByName(*Overrides);
		}
		Output.SlotSelections.Add(Selection);
	}

	Output.AssemblyId = FGuid::NewGuid();
	OnComplete.ExecuteIfBound(MoveTemp(AssemblyOutput));
}

FStructView UMetaHumanCharacterTestPipeline::GetItemAssemblyOutputReference(
	TNotNull<const UMetaHumanCollection*> Collection,
	const FMetaHumanPostAssemblyParameterOutputCollectionView& AllPostAssemblyParameters,
	const FMetaHumanPaletteItemPath& TargetItemPath,
	const FInstancedPropertyBag& ModifiedPostAssemblyParameters,
	FInstancedStruct& InCollectionAssemblyOutput) const
{
	return FStructView::Make(InCollectionAssemblyOutput.GetMutable<FMetaHumanCharacterTestAssemblyOutput>().DirectItem);
}

FInstancedStruct UMetaHumanCharacterTestPipeline::GetItemAssemblyOutputValue(
	TNotNull<const UMetaHumanCollection*> Collection,
	const FMetaHumanPostAssemblyParameterOutputCollectionView& AllPostAssemblyParameters,
	const FMetaHumanPaletteItemPath& TargetItemPath,
	const FInstancedPropertyBag& ModifiedPostAssemblyParameters,
	const FInstancedStruct& InCollectionAssemblyOutput) const
{
	return FInstancedStruct::Make(InCollectionAssemblyOutput.Get<FMetaHumanCharacterTestAssemblyOutput>().DirectItem);
}

void UMetaHumanCharacterTestPipeline::SetItemAssemblyOutputValue(
	TNotNull<const UMetaHumanCollection*> Collection,
	const FMetaHumanPostAssemblyParameterOutputCollectionView& AllPostAssemblyParameters,
	const FMetaHumanPaletteItemPath& TargetItemPath,
	const FInstancedPropertyBag& ModifiedPostAssemblyParameters,
	FInstancedStruct&& ItemAssemblyOutput,
	FInstancedStruct& InOutCollectionAssemblyOutput) const
{
	InOutCollectionAssemblyOutput.GetMutable<FMetaHumanCharacterTestAssemblyOutput>().DirectItem =
		MoveTemp(ItemAssemblyOutput.GetMutable<FMetaHumanCharacterTestItemAssemblyOutput>());
}

TSubclassOf<AActor> UMetaHumanCharacterTestPipeline::GetActorClass() const
{
	if (bGenerateTestAssembly)
	{
		return AMetaHumanCharacterTestActor::StaticClass();
	}

	unimplemented();
	return nullptr;
}

#endif // WITH_TESTS
