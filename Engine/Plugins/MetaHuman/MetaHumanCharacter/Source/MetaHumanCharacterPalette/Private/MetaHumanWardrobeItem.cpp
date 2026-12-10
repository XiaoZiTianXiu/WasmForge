// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanWardrobeItem.h"

#include "MetaHumanItemEditorPipeline.h"
#include "MetaHumanItemPipeline.h"
#include "MetaHumanCollection.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#endif
#include "UObject/Package.h"
#include "Kismet/KismetSystemLibrary.h"

#define LOCTEXT_NAMESPACE "MetaHumanWardrobeItem"

#if WITH_EDITOR
void UMetaHumanWardrobeItem::SetPipeline(TNotNull<UMetaHumanItemPipeline*> InPipeline)
{
	Pipeline = InPipeline;

	// It's not always possible for a pipeline to initialize its own editor pipeline when it's 
	// constructed, e.g. if it's in an editor module that the runtime pipeline can't depend on,
	// so we create a default editor pipeline here if one isn't already set.
	//
	// We could require callers to do this instead, but that is more error prone and doesn't have
	// any benefits other than being conceptually more correct.
	if (!Pipeline->GetEditorPipeline())
	{
		Pipeline->SetDefaultEditorPipeline();
	}

	MarkAuthoringObjectsTransactional();

	// TODO: Delete any items belonging to slots that don't exist on the new pipeline
}

void UMetaHumanWardrobeItem::MarkAuthoringObjectsTransactional()
{
	// Undo only records objects flagged RF_Transactional, and pipelines created from code don't
	// inherit that flag from this Wardrobe Item the way Details-created instanced objects do.
	if (!HasAnyFlags(RF_Transactional) || !Pipeline || !Pipeline->IsIn(this))
	{
		return;
	}

	Pipeline->SetFlags(RF_Transactional);

	UMetaHumanItemEditorPipeline* EditorPipeline = Pipeline->GetMutableEditorPipeline();
	if (EditorPipeline && EditorPipeline->IsIn(this))
	{
		EditorPipeline->SetFlags(RF_Transactional);
	}
}

void UMetaHumanWardrobeItem::SetPipelineFromClass(TSubclassOf<UMetaHumanItemPipeline> PipelineClass)
{
	if (!PipelineClass || PipelineClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Wardrobe Item pipeline class must be a concrete, current UMetaHumanItemPipeline subclass"));
		return;
	}

	if (UMetaHumanCollection::IsInCommittedCollection(this))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Wardrobe Items inside a Collection asset are edited in the staged Collection of an editing session (unreal.MetaHumanCollectionEditingSubsystem.open_collection_session)."));
		return;
	}

	if (GEditor && GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(this, false))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Close the Wardrobe Item asset editor before changing its pipeline"));
		return;
	}

	Modify();
	UMetaHumanItemPipeline* NewPipeline = NewObject<UMetaHumanItemPipeline>(this, PipelineClass, NAME_None, RF_Transactional);
	SetPipeline(NewPipeline);
	MarkPackageDirty();

	// Report the change as a Details edit would, so that an editing session staging this Wardrobe Item records it
	FPropertyChangedEvent PipelineChangedEvent(
		FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanWardrobeItem, Pipeline)),
		EPropertyChangeType::ValueSet);
	PostEditChangeProperty(PipelineChangedEvent);
}

UMetaHumanItemPipeline* UMetaHumanWardrobeItem::K2_GetPipeline() const
{
	return Pipeline;
}

const UMetaHumanItemEditorPipeline* UMetaHumanWardrobeItem::GetEditorPipeline() const
{
	return Pipeline ? Pipeline->GetEditorPipeline() : nullptr;
}

const UMetaHumanCharacterEditorPipeline* UMetaHumanWardrobeItem::GetPaletteEditorPipeline() const
{
	return GetEditorPipeline();
}
#endif // WITH_EDITOR

TObjectPtr<const UMetaHumanItemPipeline> UMetaHumanWardrobeItem::GetPipeline() const
{
	return Pipeline;
}

const UMetaHumanCharacterPipeline* UMetaHumanWardrobeItem::GetPalettePipeline() const
{
	return GetPipeline();
}

bool UMetaHumanWardrobeItem::IsExternal() const
{
	return GetOuter()->IsA<UPackage>();
}

#if WITH_EDITOR
bool UMetaHumanWardrobeItem::CanEditChange(const FProperty* InProperty) const
{
	return !UMetaHumanCollection::IsInCommittedCollection(this) && Super::CanEditChange(InProperty);
}

void UMetaHumanWardrobeItem::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UMetaHumanWardrobeItem, Pipeline))
	{
		if (Pipeline)
		{
			SetPipeline(Pipeline);
		}
	}
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
