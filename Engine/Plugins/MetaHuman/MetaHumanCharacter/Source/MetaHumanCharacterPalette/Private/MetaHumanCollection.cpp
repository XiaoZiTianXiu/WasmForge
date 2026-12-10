// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCollection.h"

#include "MetaHumanInstance.h"
#include "MetaHumanCharacterPaletteLog.h"
#include "MetaHumanCharacterPaletteProjectSettings.h"
#include "MetaHumanCharacterPipelineSpecification.h"
#include "MetaHumanCollectionEditorPipeline.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanItemPipeline.h"
#include "MetaHumanUnpackUtilities.h"
#include "MetaHumanWardrobeItem.h"

#include "ComponentReregisterContext.h"
#include "Logging/StructuredLog.h"
#include "Misc/PackageName.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

bool FMetaHumanCollectionBuiltData::IsValid() const
{
	return PaletteBuiltData.ItemBuiltData.View().SortedElements.Num() > 0;
}

UMetaHumanCollection::UMetaHumanCollection()
{
#if WITH_EDITORONLY_DATA
	DefaultInstance = CreateDefaultSubobject<UMetaHumanInstance>(TEXT("DefaultInstance"));
	// Allow the Default Instance to be referenced from other packages, such as actors in a level
	DefaultInstance->SetFlags(RF_Public);
	DefaultInstance->SetMetaHumanCollection(this);
#endif // WITH_EDITORONLY_DATA
}

#if WITH_EDITOR
void UMetaHumanCollection::MarkAsSessionStagingCopy()
{
	check(!IsAsset());
	check(!IsTemplate());
	bIsSessionStagingCopy = true;
}

bool UMetaHumanCollection::IsSessionStagingCopy() const
{
	return bIsSessionStagingCopy;
}

bool UMetaHumanCollection::IsCommittedAuthoringObject(const UObject* Object) const
{
	if (!Object || !IsAsset())
	{
		return false;
	}

	const UMetaHumanInstance* Instance = GetDefaultInstance();
	return Object == this || Object->IsIn(this)
		|| Object == Instance || Object->IsIn(Instance);
}

bool UMetaHumanCollection::IsInCommittedCollection(const UObject* Object)
{
	if (!Object)
	{
		return false;
	}
	const UMetaHumanCollection* Collection = Cast<UMetaHumanCollection>(Object);
	if (!Collection)
	{
		Collection = Object->GetTypedOuter<UMetaHumanCollection>();
	}
	return Collection && Collection->IsCommittedAuthoringObject(Object);
}

bool UMetaHumanCollection::IsDirectCollectionSetting(const FProperty* Property)
{
	if (!Property)
	{
		return false;
	}

	const FName PropertyName = Property->GetFName();
	return PropertyName == GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackPathMode)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackFolderPath);
}

bool UMetaHumanCollection::CanEditChange(const FProperty* InProperty) const
{
	if (!Super::CanEditChange(InProperty))
	{
		return false;
	}
	if (!InProperty || !IsCommittedAuthoringObject(this))
	{
		return true;
	}

	const FName PropertyName = InProperty->GetFName();
	return IsDirectCollectionSetting(InProperty)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, bAutoBuildForPreview)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, bBuildAllItemsForPreview);
}

UMetaHumanInstance* UMetaHumanCollection::K2_GetDefaultInstance() const
{
	return DefaultInstance;
}

bool UMetaHumanCollection::IsBuilt() const
{
	return GetBuiltData().IsValid();
}

void UMetaHumanCollection::SetQuality(EMetaHumanCharacterPaletteBuildQuality InQuality)
{
	if (Quality == InQuality)
	{
		// Early-out to avoid clearing built data unnecessarily
		return;
	}

	ClearBuiltData();
	Quality = InQuality;
}

void UMetaHumanCollection::Build(
	const FInstancedStruct& BuildInput,
	const FOnBuildComplete& OnComplete,
	const TArray<FMetaHumanPinnedSlotSelection>& PinnedSlotSelections,
	const TArray<FMetaHumanPaletteItemPath>& ItemsToExclude)
{
	// Build output can be very large, so it must never be recorded in a transaction. Without this
	// guard, an open transaction would record every transactional object the pipeline creates or
	// duplicates. An Undo that affects the build clears the built data instead.
	//
	// Validation, completion callbacks and delegates run with the caller's transaction restored,
	// so their authoring edits are recorded with it.
	ITransaction* const CallerTransaction = GUndo;
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);

	TSet<UObject*> ObjectsBeforeBuild;
	ForEachObjectWithOuter(this, [&ObjectsBeforeBuild](UObject* Object)
	{
		ObjectsBeforeBuild.Add(Object);
	}, EGetObjectsFlags::IncludeNestedObjects);

	// Releases anything the pipeline created during this build that ended up unreferenced, e.g.
	// intermediate objects or the output of a failed build.
	const auto ReleaseUnreferencedNewObjects = [this, &ObjectsBeforeBuild]()
	{
		TSet<UObject*> NewObjects;
		ForEachObjectWithOuter(this, [&NewObjects, &ObjectsBeforeBuild](UObject* Object)
		{
			if (!ObjectsBeforeBuild.Contains(Object))
			{
				NewObjects.Add(Object);
			}
		}, EGetObjectsFlags::IncludeNestedObjects);

		ReleaseUnreferencedBuildOutput(NewObjects);
	};

	// Validation can change items before reporting failure. Never expose old
	// Production output for the edited contents, including on early build exits.
	ClearBuiltData();
	MarkPackageDirty();

	// The built data was cleared above, so Instances assembled from it must not keep their output.
	const auto FailBuild = [this, &OnComplete, &ReleaseUnreferencedNewObjects, CallerTransaction]()
	{
		InvalidateObservedInstanceAssemblyOutputs();
		ReleaseUnreferencedNewObjects();
		TGuardValue<ITransaction*> RestoreCallerTransaction(GUndo, CallerTransaction);
		OnComplete.ExecuteIfBound(EMetaHumanBuildStatus::Failed);
	};

	if (!Pipeline
		|| !Pipeline->GetEditorPipeline())
	{
		FailBuild();
		return;
	}

	// Resolve any duplicate item keys by permuting their Variations.
	//
	// Ideally item keys should never get into this state, but it can happen e.g. there are two 
	// items referencing different assets, but then one of the assets is deleted and redirected to 
	// the other -- both items would refer to the same asset, causing a key collision.
	{
		TSet<FMetaHumanPaletteItemKey> SeenItemKeys;
		SeenItemKeys.Reserve(Items.Num());

		for (FMetaHumanCharacterPaletteItem& Item : Items)
		{
			FMetaHumanPaletteItemKey ItemKey = Item.GetItemKey();
			if (ItemKey.IsNull())
			{
				// Null items don't take part in the build, so they can't cause a collision
				continue;
			}

			if (SeenItemKeys.Contains(ItemKey))
			{
				const FName NewVariation = GenerateUniqueVariationName(ItemKey);

				UE_LOGFMT(LogMetaHumanCharacterPalette, Warning,
					"Collection '{Collection}' contained duplicate item key '{Key}'. Reassigning Variation to '{Variation}' to restore uniqueness before building.",
					GetPathName(), ItemKey.ToDebugString(), NewVariation.ToString());

				Item.Variation = NewVariation;
				ItemKey = Item.GetItemKey();
			}

			SeenItemKeys.Add(ItemKey);
		}
	}

	// Validation may change authoring, so record its edits in the caller's transaction.
	bool bIsCollectionValid = false;
	{
		TGuardValue<ITransaction*> RestoreCallerTransaction(GUndo, CallerTransaction);
		UMetaHumanCollectionEditorPipeline* MutableEditorPipeline = Pipeline->GetMutableEditorPipeline();
		bIsCollectionValid = MutableEditorPipeline && MutableEditorPipeline->ValidateCollection(this);
	}
	if (!bIsCollectionValid)
	{
		FailBuild();
		return;
	}

	TArray<FMetaHumanPaletteItemPath> LocalItemsToExclude;
	LocalItemsToExclude.Reserve(ItemsToExclude.Num());

	// Any invalid pinned slot selections detected below will be treated as a build failure, 
	// because they could have significant downstream effects that are hard to detect later, e.g. a
	// large amount of content being unintentionally built.
	{
		for (int32 Index = 0; Index < PinnedSlotSelections.Num(); Index++)
		{
			const FMetaHumanPinnedSlotSelection& PinnedSelection = PinnedSlotSelections[Index];
			if (PinnedSelection.Selection.SlotName == NAME_None)
			{
				FailBuild();
				return;
			}

			// Find out if this pinned slot has already been processed
			{
				bool bAlreadyProcessed = false;
				for (int32 CompareIndex = Index - 1; CompareIndex >= 0; CompareIndex--)
				{
					const FMetaHumanPinnedSlotSelection& CompareSelection = PinnedSlotSelections[CompareIndex];
					if (CompareSelection.Selection.ParentItemPath == PinnedSelection.Selection.ParentItemPath
						&& CompareSelection.Selection.SlotName == PinnedSelection.Selection.SlotName)
					{
						bAlreadyProcessed = true;
						break;
					}
				}

				if (bAlreadyProcessed)
				{
					continue;
				}
			}

			const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
			{
				if (PinnedSelection.Selection.ParentItemPath.IsEmpty())
				{
					ContainingPalette = this;
				}
				else
				{
					// TODO: Support nested items. These are currently not possible to create, but we want to support them in future.
					FailBuild();
					return;
				}
			}

			for (const FMetaHumanCharacterPaletteItem& Item : ContainingPalette->GetItems())
			{
				if (Item.SlotName != PinnedSelection.Selection.SlotName)
				{
					continue;
				}

				const FMetaHumanPaletteItemKey ItemKey = Item.GetItemKey();
				
				if (!PinnedSlotSelections.ContainsByPredicate(
					[&ItemKey, &PinnedSelection](const FMetaHumanPinnedSlotSelection& OtherPinnedSelection)
					{
						return OtherPinnedSelection.Selection.ParentItemPath == PinnedSelection.Selection.ParentItemPath
							&& OtherPinnedSelection.Selection.SlotName == PinnedSelection.Selection.SlotName
							&& OtherPinnedSelection.Selection.SelectedItem == ItemKey;
					}))
				{
					// This item is in the same slot as the pinned item, but is not itself pinned

					// Since each pinned slot is only processed once and each item can only be in one slot,
					// there should be no duplicates in this list.
					LocalItemsToExclude.Emplace(PinnedSelection.Selection.ParentItemPath, ItemKey);
				}
			}
		}
	}

	if (LocalItemsToExclude.Num() > 0)
	{
		for (const FMetaHumanPaletteItemPath& Item : ItemsToExclude)
		{
			LocalItemsToExclude.AddUnique(Item);
		}
	}
	else
	{
		LocalItemsToExclude = ItemsToExclude;
	}

	LocalItemsToExclude.Sort();

	TArray<FMetaHumanPinnedSlotSelection> SortedPinnedSlotSelections = PinnedSlotSelections;
	SortedPinnedSlotSelections.Sort([](const FMetaHumanPinnedSlotSelection& A, const FMetaHumanPinnedSlotSelection& B) { return A.Selection < B.Selection; });

	TOptional<EMetaHumanBuildStatus> BuildStatus;

	const UMetaHumanCollectionEditorPipeline::FBuildCollectionParams Params
	{
		.Collection = this,
		.OuterForGeneratedAssets = this,
		.SortedPinnedSlotSelections = SortedPinnedSlotSelections,
		.SortedItemsToExclude = LocalItemsToExclude,
		.BuildInput = BuildInput,
	};

	const UMetaHumanCollectionEditorPipeline::FOnBuildComplete OnBuildCollectionComplete = UMetaHumanCollectionEditorPipeline::FOnBuildComplete::CreateWeakLambda(
		this, 
		[this, OnComplete, SortedPinnedSlotSelections, &BuildStatus, &ReleaseUnreferencedNewObjects, CallerTransaction](EMetaHumanBuildStatus Status, TSharedPtr<FMetaHumanCollectionBuiltData> InBuiltData)
		{
			// A failed build may supply partial output. Never expose it as valid built data.
			if (Status == EMetaHumanBuildStatus::Succeeded && InBuiltData.IsValid() && InBuiltData->IsValid())
			{
				// Note that SortedPinnedSlotSelections may reference UObjects, but is not
				// visible to the GC while stored in the lambda capture. This will need to be
				// addressed when we make building properly async.
				InBuiltData->SortedPinnedSlotSelections = SortedPinnedSlotSelections;

				BuiltData = MoveTemp(*InBuiltData);
				bIsUnpacked = false;

				// The previous build's output was released by ClearBuiltData above
				ReleaseUnreferencedNewObjects();

				MarkPackageDirty();
			}
			else
			{
				if (Status == EMetaHumanBuildStatus::Succeeded)
				{
					UE_LOGFMT(LogMetaHumanCharacterPalette, Error,
						"Collection '{Collection}' pipeline reported success without valid built data", GetPathName());
					Status = EMetaHumanBuildStatus::Failed;
				}
				InvalidateObservedInstanceAssemblyOutputs();
				ReleaseUnreferencedNewObjects();
			}

			{
				TGuardValue<ITransaction*> RestoreCallerTransaction(GUndo, CallerTransaction);
				OnComplete.ExecuteIfBound(Status);
			}

			if (Status == EMetaHumanBuildStatus::Succeeded)
			{
				// Notify any in-memory MetaHuman Instances that reference this Collection that
				// their assembly output is now stale.
				//
				// Done before broadcasting delegates so that dependent Instances are in a safe
				// state before the delegate listeners have the chance to look at them.
				InvalidateObservedInstanceAssemblyOutputs();

				TGuardValue<ITransaction*> RestoreCallerTransaction(GUndo, CallerTransaction);
				PRAGMA_DISABLE_DEPRECATION_WARNINGS
				OnPaletteBuilt.Broadcast(Quality);
				PRAGMA_ENABLE_DEPRECATION_WARNINGS

				OnCollectionBuilt.Broadcast();
			}

			BuildStatus = Status;
		});

	Pipeline->GetEditorPipeline()->BuildCollection(Params, OnBuildCollectionComplete);

	// For now, we rely on BuildCollection completing synchronously.
	//
	// In future, there will be proper support for async builds and a synchronisation mechanism to
	// handle functions such as SetQuality being called during a build.
	check(BuildStatus.IsSet());
}

void UMetaHumanCollection::Build(
	const FInstancedStruct& BuildInput,
	EMetaHumanCharacterPaletteBuildQuality InQuality,
	ITargetPlatform* TargetPlatform,
	const FOnBuildComplete& OnComplete,
	const TArray<FMetaHumanPinnedSlotSelection>& PinnedSlotSelections,
	const TArray<FMetaHumanPaletteItemPath>& ItemsToExclude)
{
	Build(BuildInput, OnComplete, PinnedSlotSelections, ItemsToExclude);
}

void UMetaHumanCollection::ClearBuiltData()
{
	const TSet<UObject*> PreviousBuildOutput = CollectBuiltDataSubobjects();

	BuiltData = FMetaHumanCollectionBuiltData();
	bIsUnpacked = false;

	// Explicitly mark unneeded build output objects as transient and clear flags such as 
	// RF_Standalone that would keep them in memory.
	ReleaseUnreferencedBuildOutput(PreviousBuildOutput);
}

TSet<UObject*> UMetaHumanCollection::CollectBuiltDataSubobjects() const
{
	// Unpacked output lives in its own packages, so it's never in this Collection's outer chain
	return UE::MetaHuman::UnpackUtilities::GetAllSubobjectsOfOwnerFromStruct(
		FMetaHumanCollectionBuiltData::StaticStruct(),
		&BuiltData,
		this,
		/*bRecursive=*/ true);
}

void UMetaHumanCollection::ReleaseUnreferencedBuildOutput(const TSet<UObject*>& BuildOutputObjects)
{
	if (BuildOutputObjects.IsEmpty())
	{
		return;
	}

	TArray<UObject*> Roots;
	Roots.Add(this);
	const TSet<UObject*> ReferencedObjects = UE::MetaHuman::UnpackUtilities::GetAllSubobjectsOfOwnerFromRoots(Roots, this, /*bRecursive=*/ true);

	for (UObject* Object : BuildOutputObjects)
	{
		if (IsValid(Object)
			&& Object->IsInOuter(this)
			&& !ReferencedObjects.Contains(Object))
		{
			// These flag changes are deliberately not transacted. Built data is never restored by
			// an Undo, so nothing can reference these objects again.
			Object->SetFlags(RF_Transient);
			Object->ClearFlags(RF_Public | RF_Standalone);
		}
	}
}

void UMetaHumanCollection::InvalidateObservedInstanceAssemblyOutputs()
{
	// Include the owned default even if its Collection reference was restored independently.
	if (DefaultInstance && DefaultInstance->GetMetaHumanCollection() != this)
	{
		DefaultInstance->ClearAssemblyOutput();
		DefaultInstance->NotifyAssemblyOutputInvalidated();
	}

	for (TObjectIterator<UMetaHumanInstance> It; It; ++It)
	{
		UMetaHumanInstance* const Instance = *It;
		if (!Instance
			|| Instance->HasAnyFlags(RF_ClassDefaultObject)
			|| Instance->GetMetaHumanCollection() != this)
		{
			continue;
		}

		Instance->ClearAssemblyOutput();
		Instance->NotifyAssemblyOutputInvalidated();
	}
}

void UMetaHumanCollection::ReconcileAuthoringUndo()
{
	ClearBuiltData();
	InvalidateObservedInstanceAssemblyOutputs();
}

void UMetaHumanCollection::ReconcileDefaultInstanceUndo()
{
	if (DefaultInstance)
	{
		DefaultInstance->ClearAssemblyOutput();
		DefaultInstance->NotifyAssemblyOutputInvalidated();
	}
}

void UMetaHumanCollection::RefreshBuildCacheGuid()
{
	BuildCacheGuid = FGuid::NewGuid();
}

void UMetaHumanCollection::UnpackAssets(const FOnMetaHumanCharacterAssetsUnpacked& OnComplete)
{
	if (bIsUnpacked)
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "Failed to unpack assets from Collection {Collection}: Already unpacked", GetPathName());

		OnComplete.ExecuteIfBound(EMetaHumanCharacterAssetsUnpackResult::Failed);
		return;
	}

	if (!Pipeline
		|| !Pipeline->GetEditorPipeline())
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "Failed to unpack assets from Collection {Collection}: No pipeline is set", GetPathName());

		OnComplete.ExecuteIfBound(EMetaHumanCharacterAssetsUnpackResult::Failed);
		return;
	}

	// Unpacking assets causes a lot of calls to LoadPackage to look for existing packages on disk.
	//
	// LoadPackage includes a FGlobalComponentReregisterContext, which is an expensive operation, 
	// so to avoid repeatedly hitting this during unpacking, we do it once here and the inner 
	// FGlobalComponentReregisterContexts will be no-ops.
	FGlobalComponentReregisterContext ComponentReregisterContext;

	// Unpacking can't be undone. It moves objects into new packages, so a transaction would record
	// large objects and only partially restore them. bIsUnpacked and the built data are
	// NonTransactional for the same reason.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);

	Pipeline->GetEditorPipeline()->UnpackCollectionAssets(this, BuiltData, UMetaHumanCharacterEditorPipeline::FOnUnpackComplete::CreateWeakLambda(
		this,
		[OnComplete, this](EMetaHumanBuildStatus Result)
		{
			if (Result == EMetaHumanBuildStatus::Failed)
			{
				UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "Failed to unpack assets from Collection {Collection}: Pipeline reported failure", GetPathName());

				OnComplete.ExecuteIfBound(EMetaHumanCharacterAssetsUnpackResult::Failed);
				return;
			}

			bIsUnpacked = true;
			MarkPackageDirty();

			OnComplete.ExecuteIfBound(EMetaHumanCharacterAssetsUnpackResult::Succeeded);
		}));
}

void UMetaHumanCollection::SetDefaultPipeline()
{
	// If this is a blueprint class, the project code should load it at startup to avoid a hitch here.
	TSubclassOf<UMetaHumanCollectionPipeline> PipelineClass = GetDefault<UMetaHumanCharacterPaletteProjectSettings>()->DefaultCharacterPipelineClass.LoadSynchronous();

	if (PipelineClass)
	{
		SetPipeline(NewObject<UMetaHumanCollectionPipeline>(this, PipelineClass));
	}
	else
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error,
			"Failed to load DefaultCharacterPipelineClass: {DefaultClass}", 
			GetDefault<UMetaHumanCharacterPaletteProjectSettings>()->DefaultCharacterPipelineClass.ToString());
	}
}

void UMetaHumanCollection::SetPipeline(UMetaHumanCollectionPipeline* InPipeline)
{		
	Pipeline = InPipeline;

	// It's not always possible for a pipeline to initialize its own editor pipeline when it's 
	// constructed, e.g. if it's in an editor module that the runtime pipeline can't depend on,
	// so we create a default editor pipeline here if one isn't already set.
	//
	// We could require callers to do this instead, but that is more error prone and doesn't have
	// any benefits other than being conceptually more correct.
	if (Pipeline && !Pipeline->GetEditorPipeline())
	{
		Pipeline->SetDefaultEditorPipeline();
	}

	MarkAuthoringObjectsTransactional();

	// TODO: Delete any items belonging to slots that don't exist on the new pipeline

	OnPipelineChanged.Broadcast();
}

void UMetaHumanCollection::SetPipelineFromClass(TSubclassOf<UMetaHumanCollectionPipeline> InPipelineClass)
{
	if (InPipelineClass)
	{
		SetPipeline(NewObject<UMetaHumanCollectionPipeline>(this, InPipelineClass, NAME_None, GetMaskedFlags(RF_Transactional)));
	}
}

void UMetaHumanCollection::MarkAuthoringObjectsTransactional()
{
	// When the Collection is transactional, its owned authoring objects need to be transactional
	// too: they are separate UObjects, and recording the Collection does not record edits to them.
	// Mark those objects explicitly, rather than every nested object, so generated build output
	// stays outside transaction history. Leave referenced assets' transaction flags unchanged.

	if (!HasAnyFlags(RF_Transactional))
	{
		return;
	}

	DefaultInstance->SetFlags(RF_Transactional);

	if (Pipeline && Pipeline->IsIn(this))
	{
		Pipeline->SetFlags(RF_Transactional);

		UMetaHumanCollectionEditorPipeline* EditorPipeline = Pipeline->GetMutableEditorPipeline();
		if (EditorPipeline && EditorPipeline->IsIn(this))
		{
			EditorPipeline->SetFlags(RF_Transactional);
		}
	}

	for (const FMetaHumanCharacterPaletteItem& Item : Items)
	{
		if (Item.WardrobeItem && Item.WardrobeItem->IsIn(this))
		{
			Item.WardrobeItem->SetFlags(RF_Transactional);
			Item.WardrobeItem->MarkAuthoringObjectsTransactional();
		}
	}
}

const UMetaHumanCollectionEditorPipeline* UMetaHumanCollection::GetEditorPipeline() const
{
	return Pipeline ? Pipeline->GetEditorPipeline() : nullptr;
}

const UMetaHumanCharacterEditorPipeline* UMetaHumanCollection::GetPaletteEditorPipeline() const
{
	return GetEditorPipeline();
}

bool UMetaHumanCollection::TryRemoveItem(const FMetaHumanPaletteItemKey& ExistingKey)
{
	if (!Super::TryRemoveItem(ExistingKey))
	{
		return false;
	}

	// Remove any slot selections that rely on this item from the Default Instance.
	//
	// Note that there could still be other Instances that will now have "dangling" selections of 
	// this item. These will still need to be handled gracefully, but at least the Default Instance
	// will be in a clean state.

	const FMetaHumanPaletteItemPath ExistingItemPath(ExistingKey);

	TArray<FMetaHumanPipelineSlotSelection> SelectionsToRemove;
	for (const FMetaHumanPipelineSlotSelectionData& SelectionData : DefaultInstance->GetSlotSelectionData())
	{
		if (SelectionData.Selection.GetSelectedItemPath().IsEqualOrChildPathOf(ExistingItemPath))
		{
			SelectionsToRemove.Add(SelectionData.Selection);
		}
	}

	if (SelectionsToRemove.Num() > 0)
	{
		DefaultInstance->Modify();
	}
	for (const FMetaHumanPipelineSlotSelection& Selection : SelectionsToRemove)
	{
		DefaultInstance->TryRemoveSlotSelection(Selection);
	}

	return true;
}

bool UMetaHumanCollection::TryImportWardrobeItem(FName SlotName, TNotNull<const UMetaHumanWardrobeItem*> SourceWardrobeItem, FMetaHumanPaletteItemKey& OutNewItemKey)
{
	UMetaHumanCollectionEditorPipeline* EditorPipeline = Pipeline ? Pipeline->GetMutableEditorPipeline() : nullptr;
	if (!EditorPipeline)
	{
		return false;
	}

	FMetaHumanCharacterPaletteItem NewItem;
	if (!EditorPipeline->TryCreateItemForImport(this, SlotName, SourceWardrobeItem, NewItem))
	{
		return false;
	}

	if (!NewItem.WardrobeItem)
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "TryImportWardrobeItem: TryCreateItemForImport returned an item with no WardrobeItem");
		return false;
	}

	if (NewItem.WardrobeItem->IsExternal())
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error,
			"TryImportWardrobeItem: TryCreateItemForImport returned an external WardrobeItem. Imported items must be internal, i.e. have the Collection as their Outer.");
		return false;
	}

	NewItem.Variation = GenerateUniqueVariationName(NewItem.GetItemKey());
	NewItem.DisplayName = NewItem.GetOrGenerateDisplayName();

	if (!TryAddItem(NewItem))
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "TryImportWardrobeItem: Failed to add imported item to Collection");
		return false;
	}

	OutNewItemKey = NewItem.GetItemKey();
	return true;
}

void UMetaHumanCollection::CopyContentsFrom(TNotNull<const UMetaHumanCollection*> Other)
{
	ClearBuiltData();

	// Save this collection into the transaction buffer after clearing built data, as it may be large
	Modify();

	CopyContentsFromPalette(Other);

	// Pipeline shouldn't be nullptr for collections that are in use, but handle it just in case
	if (Other->GetPipeline())
	{
		Pipeline = DuplicateObject<UMetaHumanCollectionPipeline>(Other->GetPipeline(), this);
	}
	else
	{
		Pipeline = nullptr;
	}

	DefaultInstance->CopyContentsFrom(Other->DefaultInstance);
	DefaultInstance->SetMetaHumanCollection(this);

	BuildCacheGuid = Other->BuildCacheGuid;

	// The duplicated objects carry the other Collection's flags rather than this one's
	MarkAuthoringObjectsTransactional();
}

UMetaHumanCollectionPipeline* UMetaHumanCollection::GetMutablePipeline()
{
	return Pipeline;
}

#endif // WITH_EDITOR
	
const UMetaHumanCollectionPipeline* UMetaHumanCollection::GetPipeline() const
{
	return Pipeline;
}

const UMetaHumanCharacterPipeline* UMetaHumanCollection::GetPalettePipeline() const
{
	return GetPipeline();
}

const FMetaHumanCollectionBuiltData& UMetaHumanCollection::GetBuiltData() const
{
	return BuiltData;
}

const FMetaHumanCollectionBuiltData& UMetaHumanCollection::GetBuiltData(EMetaHumanCharacterPaletteBuildQuality InQuality) const
{
	return BuiltData;
}

EMetaHumanCharacterPaletteBuildQuality UMetaHumanCollection::GetQuality() const
{
	return Quality;
}

#if WITH_EDITOR

TNotNull<const UMetaHumanInstance*> UMetaHumanCollection::GetDefaultInstance() const
{
	return DefaultInstance;
}

TArray<UClass*> UMetaHumanCollection::GetDisallowedPipelineClasses() const
{
	static const FName MetaHumanCreatorOnlyTag(TEXT("MetaHumanCreatorOnly"));

	TArray<UClass*> Disallowed;
	for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
	{
		UClass* Class = *ClassIt;
		if (Class->IsChildOf(UMetaHumanCollectionPipeline::StaticClass())
			&& Class->HasMetaData(MetaHumanCreatorOnlyTag))
		{
			Disallowed.Add(Class);
		}
	}

	return Disallowed;
}

TNotNull<UMetaHumanInstance*> UMetaHumanCollection::GetMutableDefaultInstance()
{
	return DefaultInstance;
}

void UMetaHumanCollection::PostInitProperties()
{
	Super::PostInitProperties();

	if (!IsTemplate())
	{
		BuildCacheGuid = FGuid::NewGuid();
	}
}

void UMetaHumanCollection::PostLoad()
{
	Super::PostLoad();

	// Collections saved before their authoring objects were made transactional need fixing up
	MarkAuthoringObjectsTransactional();
}

void UMetaHumanCollection::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	if (Quality == EMetaHumanCharacterPaletteBuildQuality::Preview)
	{
		UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "MetaHuman Collection {Name} is set to Preview quality. Preview quality Collections should not be saved or cooked.",
			GetPathName());

		// Clear out the Preview built data so that it doesn't get saved if the save goes ahead
		ClearBuiltData();
	}
	
	Super::PreSave(ObjectSaveContext);
}

void UMetaHumanCollection::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, Pipeline))
	{
		SetPipeline(Pipeline);
	}
}

#endif // WITH_EDITOR

TArray<FMetaHumanPipelineSlotSelectionData> UMetaHumanCollection::PropagateVirtualSlotSelections(const TArray<FMetaHumanPipelineSlotSelectionData>& Selections) const
{
	TArray<FMetaHumanPipelineSlotSelectionData> Result;
	Result.Reserve(Selections.Num());

	for (const FMetaHumanPipelineSlotSelectionData& SelectionData : Selections)
	{
		const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
		FMetaHumanCharacterPaletteItem Item;
		if (!TryResolveItem(SelectionData.Selection.GetSelectedItemPath(), ContainingPalette, Item))
		{
			// This selection will be dropped from the result and only the valid selections will be returned
			continue;
		}

		if (!Item.WardrobeItem
			|| Item.WardrobeItem->PrincipalAsset.IsNull())
		{
			// Drop the selection if the item isn't valid
			continue;
		}

		const UMetaHumanCharacterPipeline* ParentPipeline = ContainingPalette->GetPalettePipeline();
		TNotNull<const UMetaHumanCharacterPipelineSpecification*> PipelineSpec = ParentPipeline->GetSpecification();

		TOptional<FName> ResolvedSlotName = PipelineSpec->ResolveRealSlotName(SelectionData.Selection.SlotName);
		if (!ResolvedSlotName.IsSet())
		{
			UE_LOGFMT(LogMetaHumanCharacterPalette, Error, "Failed to resolve virtual slot {VirtualSlot} to a real slot on specification {PipelineSpec}",
				SelectionData.Selection.SlotName.ToString(), PipelineSpec->GetPathName());

			continue;
		}

		FMetaHumanPipelineSlotSelectionData& NewSelection = Result.Add_GetRef(SelectionData);
		NewSelection.Selection.SlotName = ResolvedSlotName.GetValue();
	}

	return Result;
}

#if WITH_EDITORONLY_DATA

FString UMetaHumanCollection::GetUnpackFolder() const
{
	switch (UnpackPathMode)
	{
		case EMetaHumanCharacterUnpackPathMode::SubfolderNamedForPalette:
		{
			return GetPackage()->GetName();
		}
		case EMetaHumanCharacterUnpackPathMode::Relative:
		{
			FString UnpackFolder = FPackageName::GetLongPackagePath(GetPackage()->GetName());

			if (UnpackFolderPath.Len() > 0)
			{
				UnpackFolder /= UnpackFolderPath;
			}

			return UnpackFolder;
		}
		case EMetaHumanCharacterUnpackPathMode::Absolute:
		{
			return UnpackFolderPath;
		}
		default:
		{
			checkNoEntry();
			return FString(TEXT(""));
		}
	}
}

#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR
void UMetaHumanCollection::OnItemsModified()
{
	// The built data is invalid as soon as any items are modified on the Collection
	ClearBuiltData();

	MarkAuthoringObjectsTransactional();
}

#endif // WITH_EDITOR
