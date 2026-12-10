// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterEditorCostumeTools.h"

#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterEditorActorInterface.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "MetaHumanInstance.h"
#include "MetaHumanCharacterPipelineSpecification.h"
#include "MetaHumanCollection.h"
#include "MetaHumanWardrobeItem.h"

#include "Editor/EditorEngine.h"
#include "InteractiveToolManager.h"
#include "SceneManagement.h"
#include "TargetInterfaces/PrimitiveComponentBackedTarget.h"
#include "Tools/MetaHumanCharacterEditorToolTargetUtil.h"
#include "ToolTargetManager.h"

#define LOCTEXT_NAMESPACE "MetaHumanCharacterEditor"

extern UNREALED_API UEditorEngine* GEditor;

bool UMetaHumanCharacterEditorCostumeToolBuilder::CanBuildTool(const FToolBuilderState& InSceneState) const
{
	const int32 NumTargets = InSceneState.TargetManager->CountSelectedAndTargetableWithPredicate(InSceneState, GetTargetRequirements(), [](UActorComponent& Component)
		{
			return Component.GetOwner()->Implements<UMetaHumanCharacterEditorActorInterface>();
		});

	// Restrict the tool to a single target
	return NumTargets == 1;
}

UInteractiveTool* UMetaHumanCharacterEditorCostumeToolBuilder::BuildTool(const FToolBuilderState& InSceneState) const
{
	UToolTarget* Target = InSceneState.TargetManager->BuildFirstSelectedTargetable(InSceneState, GetTargetRequirements());
	check(Target);

	switch (ToolType)
	{
	case EMetaHumanCharacterCostumeEditingTool::Costume:
	{
		UMetaHumanCharacterEditorCostumeTool* CostumeTool = NewObject<UMetaHumanCharacterEditorCostumeTool>(InSceneState.ToolManager);
		CostumeTool->SetTarget(Target);
		CostumeTool->SetTargetWorld(InSceneState.World);
		return CostumeTool;
	}

	default:
		checkNoEntry();
	}

	return nullptr;
}

const FToolTargetTypeRequirements& UMetaHumanCharacterEditorCostumeToolBuilder::GetTargetRequirements() const
{
	static FToolTargetTypeRequirements TypeRequirements(
		TArray<const UClass*>
	{
		UPrimitiveComponentBackedTarget::StaticClass()
	}
	);

	return TypeRequirements;
}

void UMetaHumanCharacterEditorCostumeTool::Setup()
{
	Super::Setup();

	SetToolDisplayName(LOCTEXT("CostumeToolName", "Costume"));

	UMetaHumanCharacter* Character = UE::ToolTarget::GetTargetMetaHumanCharacter(Target);
	check(Character);

	UMetaHumanCharacterEditorSubsystem* Subsystem = UMetaHumanCharacterEditorSubsystem::Get();

	PropertyObject = NewObject<UMetaHumanCharacterEditorCostumeToolProperties>();
	PropertyObject->Character = Character;
	PropertyObject->Collection = Subsystem->GetPreviewCollection(Character);

	AddToolPropertySource(PropertyObject);

	UpdateCostumeItems();
}

void UMetaHumanCharacterEditorCostumeTool::UpdateCostumeItems()
{
	if (!PropertyObject || !PropertyObject->Collection)
	{
		return;
	}

	TArray<TObjectPtr<UMetaHumanCharacterEditorCostumeItem>>& CostumeItems = PropertyObject->CostumeItems;
	CostumeItems.Reset();

	TNotNull<const UMetaHumanInstance*> MetaHumanInstance = PropertyObject->Collection->GetDefaultInstance();
	const TArray<FMetaHumanPipelineSlotSelectionData>& SlotSelections = MetaHumanInstance->GetSlotSelectionData();
	for (const FMetaHumanPipelineSlotSelectionData& SlotSelection : SlotSelections)
	{
		if (SlotSelection.Selection.SlotName == UE::MetaHuman::CharacterPipelineSlots::Character)
		{
			continue;
		}

		const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
		FMetaHumanCharacterPaletteItem Item;
		if (!PropertyObject->Collection->TryResolveItem(SlotSelection.Selection.GetSelectedItemPath(), ContainingPalette, Item)
			|| !Item.WardrobeItem)
		{
			continue;
		}

		UMetaHumanCharacterEditorCostumeItem* NewItem = NewObject<UMetaHumanCharacterEditorCostumeItem>();
		if (NewItem)
		{
			const FMetaHumanPaletteItemPath ItemPath = SlotSelection.Selection.GetSelectedItemPath();

			NewItem->SlotName = SlotSelection.Selection.SlotName;
			NewItem->ItemPath = ItemPath;
			NewItem->WardrobeItem = Item.WardrobeItem;
			NewItem->InstanceParameters = MetaHumanInstance->GetCurrentInstanceParametersForItem(ItemPath);

			TMap<FMetaHumanPaletteItemPath, FInstancedPropertyBag> AssemblyParams = MetaHumanInstance->GetAssemblyParameters();
			if (const FInstancedPropertyBag* AssemblyParameters = AssemblyParams.Find(ItemPath))
			{
				NewItem->DefaultValues = *AssemblyParameters;
			}

			CostumeItems.Add(NewItem);
		}
	}
}

#undef LOCTEXT_NAMESPACE 
