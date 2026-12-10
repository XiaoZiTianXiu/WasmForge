// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanEditingSessionUtils.h"

#include "MetaHumanCollection.h"
#include "MetaHumanInstance.h"
#include "MetaHumanPipelineSlotSelection.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Serialization/ArchiveUObject.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

namespace
{
class FLoadedSoftReferenceFinder : public FArchiveUObject
{
public:
	FLoadedSoftReferenceFinder(UObject* InRoot, TArray<UObject*>& InReferences)
		: Root(InRoot)
		, References(InReferences)
	{
		SetIsSaving(true);
		ArNoDelta = true;
		ArIsObjectReferenceCollector = true;
		// Soft properties otherwise skip a nonpersistent reference collector entirely.
		ArIsModifyingWeakAndStrongReferences = true;
		ArShouldSkipBulkData = true;
	}

	virtual FArchive& operator<<(FSoftObjectPath& Path) override
	{
		AddLoadedReference(Path);
		return *this;
	}

	virtual FArchive& operator<<(FSoftObjectPtr& Object) override
	{
		AddLoadedReference(Object.ToSoftObjectPath());
		return *this;
	}

	virtual FArchive& operator<<(FWeakObjectPtr& Object) override
	{
		return *this;
	}

	virtual FArchive& operator<<(UObject*& Object) override
	{
		return *this;
	}

private:
	void AddLoadedReference(const FSoftObjectPath& Path)
	{
		// Undo must not load assets or rewrite references, including weak-pointer caches.
		UObject* Object = Path.ResolveObject();
		if (Object && Object->IsIn(Root))
		{
			References.AddUnique(Object);
		}
	}

	UObject* Root;
	TArray<UObject*>& References;
};

// Outer membership includes retired objects, so follow references to find the current graph instead.
// Include Root and its reachable subobjects, including references through transient properties and
// already-loaded soft references. References outside Root's outer chain are neither included nor traversed.
TSet<UObject*> CollectReferencedObjects(UObject* Root)
{
	TArray<UObject*> PendingObjects{ Root };
	TSet<UObject*> ReferencedObjects{ Root };
	for (int32 Index = 0; Index < PendingObjects.Num(); ++Index)
	{
		TArray<UObject*> References;
		FReferenceFinder Finder(References, Root, false, true, false, false);
		Finder.FindReferences(PendingObjects[Index]);
		FLoadedSoftReferenceFinder SoftFinder(Root, References);
		PendingObjects[Index]->Serialize(SoftFinder);
		for (UObject* Reference : References)
		{
			bool bAlreadyReferenced = false;
			ReferencedObjects.Add(Reference, &bAlreadyReferenced);
			if (!bAlreadyReferenced && IsValid(Reference) && Reference->IsIn(Root))
			{
				PendingObjects.Add(Reference);
			}
		}
	}
	return ReferencedObjects;
}
}

namespace UE::MetaHuman::Private
{
bool FReferencedObjectCache::IsObjectReferencedByRoot(UObject* Root, UObject* Object)
{
	if (!Root || !Object)
	{
		return false;
	}
	if (Root == Object)
	{
		return true;
	}
	const TSet<UObject*>* ReferencedObjects = ReferencedObjectsByRoot.Find(Root);
	if (!ReferencedObjects)
	{
		ReferencedObjects = &ReferencedObjectsByRoot.Add(Root, CollectReferencedObjects(Root));
	}
	return ReferencedObjects->Contains(Object);
}

bool SucceedOrRaiseScriptError(const TValueOrError<void, FText>& Result)
{
	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().ToString());
		return false;
	}
	return true;
}

FString DescribeSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	return FString::Printf(TEXT("Selection %s/%s"), *Selection.ParentItemPath.ToDebugString(), *Selection.SlotName.ToString());
}

FString DescribePropertyChange(const UObject* Session, const UObject* ChangedObject, const FPropertyChangedEvent& Event)
{
	const FName PropertyName = Event.MemberProperty ? Event.MemberProperty->GetFName() : NAME_None;
	return FString::Printf(TEXT("%s.%s"), *ChangedObject->GetPathName(Session), *PropertyName.ToString());
}

TValueOrError<void, FText> ValidateCollectionForUnpack(const UMetaHumanCollection* Collection)
{
	if (!IsValid(Collection)
		|| !Collection->GetOuter()->IsA<UPackage>()
		|| Collection->GetQuality() != EMetaHumanCharacterPaletteBuildQuality::Production
		|| !Collection->IsBuilt())
	{
		return MakeError(LOCTEXT("UnpackNotBuilt", "Unpack requires a Collection built for Production. Apply changes first; Unpack never builds implicitly."));
	}
	return MakeValue();
}

TValueOrError<void, FText> UnpackValidatedCollection(UMetaHumanCollection* Collection, TFunction<void()> OnCompleted)
{
	struct FUnpackResult
	{
		bool bCompleted = false;
		bool bSucceeded = false;
	};
	TSharedRef<FUnpackResult> Result = MakeShared<FUnpackResult>();
	Collection->UnpackAssets(FOnMetaHumanCharacterAssetsUnpacked::CreateLambda(
		[StrongCollection = TStrongObjectPtr<UMetaHumanCollection>(Collection), Result, OnCompleted = MoveTemp(OnCompleted)](EMetaHumanCharacterAssetsUnpackResult Status)
		{
			Result->bCompleted = true;
			Result->bSucceeded = Status == EMetaHumanCharacterAssetsUnpackResult::Succeeded;
			// Failed unpack may already have moved assets. Refresh both outcomes without rebuilding.
			for (TObjectIterator<UMetaHumanInstance> Instance; Instance; ++Instance)
			{
				if (!Instance->IsTemplate() && Instance->GetMetaHumanCollection() == StrongCollection.Get())
				{
					Instance->ClearAssemblyOutput();
					Instance->NotifyAssemblyOutputInvalidated();
				}
			}
			if (OnCompleted)
			{
				OnCompleted();
			}
			StrongCollection->OnCollectionBuilt.Broadcast();
		}));
	if (!Result->bCompleted)
	{
		return MakeError(LOCTEXT("UnpackNotSynchronous", "Collection unpack must complete synchronously; the pipeline did not invoke its completion callback before returning."));
	}
	if (!Result->bSucceeded)
	{
		return MakeError(LOCTEXT("UnpackFailed", "Collection unpack failed; assets may already have moved. Check the pipeline log."));
	}
	return MakeValue();
}

const FInstancedPropertyBag* FindDeclaredInstanceParameters(TNotNull<const UMetaHumanCollection*> Collection, const FMetaHumanPaletteItemPath& ItemPath)
{
	const FMetaHumanPipelineBuiltData* ItemBuiltData = Collection->GetBuiltData().PaletteBuiltData.ItemBuiltData.View().Find(ItemPath);
	return ItemBuiltData && ItemBuiltData->AssemblyParameters.IsValid() ? &ItemBuiltData->AssemblyParameters : nullptr;
}
}

#undef LOCTEXT_NAMESPACE
