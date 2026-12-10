// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Decorations/MovieSceneDecorationContainer.h"

#include "Decorations/IMovieSceneLifetimeDecoration.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "UObject/PropertyTag.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneDecorationContainer)

bool FMovieSceneDecorationEntry::SerializeFromMismatchedTag(const FPropertyTag& InPropertyTag, FStructuredArchive::FSlot InSlot)
{
	if (InPropertyTag.Type == NAME_ObjectProperty)
	{
		TObjectPtr<UObject> OldDecorationObject = nullptr;
		InSlot << OldDecorationObject;

		if (OldDecorationObject)
		{
			Struct.InitializeAs<FMovieSceneDecorationObject>().Decoration = OldDecorationObject;
		}

		return true;
	}

	return false;
}

UObject* FMovieSceneDecorationEntry::GetDecorationObject() const
{
	const FMovieSceneDecorationObject* const DecorationObject = Struct.GetPtr<FMovieSceneDecorationObject>();
	return DecorationObject ? DecorationObject->Decoration : nullptr;
}

UObject* FMovieSceneDecorationContainer::FindDecoration(const TSubclassOf<UObject>& InClass) const
{
	if (UClass* Class = InClass.Get())
	{
		for (const FMovieSceneDecorationEntry& DecorationEntry : Decorations)
		{
			UObject* const Decoration = DecorationEntry.GetDecorationObject();
			if (Decoration && Decoration->IsA(Class))
			{
				return Decoration;
			}
		}
	}
	return nullptr;
}

void FMovieSceneDecorationContainer::AddDecoration(UObject* InDecoration, UObject* InOuter, TFunctionRef<void(UObject*)> InEvent)
{
	check(InDecoration && InOuter);

	if (!ensureMsgf(FindDecoration(InDecoration->GetClass()) == nullptr, TEXT("Attempting to add a decoration when one of the same type already exists. This request will be ignored.")))
	{
		return;
	}

	if (!ensureMsgf(InDecoration->IsIn(InOuter->GetOutermost()), TEXT("Attempting to add a decoration from a different package - this is not allowed.")))
	{
		return;
	}

	Decorations.AddDefaulted_GetRef().Struct.InitializeAs<FMovieSceneDecorationObject>(InDecoration);
	InEvent(InDecoration);
}

UObject* FMovieSceneDecorationContainer::GetOrCreateDecoration(const TSubclassOf<UObject>& InClass, UObject* InOuter, TFunctionRef<void(UObject*)> InEvent)
{
	UObject* Found = FindDecoration(InClass);
	if (!Found)
	{
		Found = NewObject<UObject>(InOuter, InClass, NAME_None, RF_Transactional);
		Decorations.AddDefaulted_GetRef().Struct.InitializeAs<FMovieSceneDecorationObject>(Found);
		InEvent(Found);
	}
	return Found;
}

void FMovieSceneDecorationContainer::RemoveDecoration(const TSubclassOf<UObject>& InClass, TFunctionRef<void(UObject*)> InEvent)
{
	UClass* const Class = InClass.Get();
	if (!Class)
	{
		return;
	}

	// Settle the array before notifying, because a notification may itself add or remove decorations
	TArray<UObject*, TInlineAllocator<1>> RemovedDecorations;

	for (int32 Index = Decorations.Num() - 1; Index >= 0; --Index)
	{
		UObject* const Decoration = Decorations[Index].GetDecorationObject();
		if (Decoration && Decoration->IsA(Class))
		{
			RemovedDecorations.Add(Decoration);
			Decorations.RemoveAtSwap(Index);
		}
	}

	for (UObject* const RemovedDecoration : RemovedDecorations)
	{
		InEvent(RemovedDecoration);
	}
}

bool FMovieSceneDecorationContainer::RemoveDecoration(const UScriptStruct* const InStruct)
{
	if (!InStruct)
	{
		return false;
	}

	const int32 NumRemoved = Decorations.RemoveAllSwap([InStruct](const FMovieSceneDecorationEntry& DecorationEntry)
		{
			return DecorationEntry.Struct.GetScriptStruct() == InStruct;
		});

	return NumRemoved > 0;
}

TArray<TObjectPtr<UObject>> FMovieSceneDecorationContainer::GetDecorationObjects() const
{
	TArray<TObjectPtr<UObject>> OutArray;
	OutArray.Reserve(Decorations.Num());
	ForEachObjectDecoration([&OutArray](UObject* const InDecoration)
		{
			OutArray.Add(InDecoration);
		});
	return OutArray;
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
TArray<TObjectPtr<UObject>> FMovieSceneDecorationContainer::GetDecorations() const
{
	return GetDecorationObjects();
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void FMovieSceneDecorationContainer::ForEachObjectDecoration(TFunctionRef<void(UObject*)> InCallback) const
{
	for (const FMovieSceneDecorationEntry& DecorationEntry : Decorations)
	{
		if (UObject* const Decoration = DecorationEntry.GetDecorationObject())
		{
			InCallback(Decoration);
		}
	}
}

void FMovieSceneDecorationContainer::ForEachObjectDecorationBreakable(TFunctionRef<bool(UObject*)> InCallback) const
{
	for (const FMovieSceneDecorationEntry& DecorationEntry : Decorations)
	{
		UObject* const Decoration = DecorationEntry.GetDecorationObject();
		if (Decoration && !InCallback(Decoration))
		{
			return;
		}
	}
}

bool FMovieSceneDecorationContainer::RemoveNulls()
{
	const int32 NumRemoved = Decorations.RemoveAll([](const FMovieSceneDecorationEntry& InEntry)
		{
			// An object entry goes away when its decoration is null. An empty entry always goes away, but a valid struct decoration is kept.
			if (const FMovieSceneDecorationObject* const DecorationObject = InEntry.Struct.GetPtr<FMovieSceneDecorationObject>())
			{
				return DecorationObject->Decoration == nullptr;
			}
			return !InEntry.Struct.IsValid();
		});
	return NumRemoved > 0;
}

TArray<TPair<int32, FMovieSceneDecorationEntry>> FMovieSceneDecorationContainer::ExtractTransientDecorations()
{
	TArray<TPair<int32, FMovieSceneDecorationEntry>> TransientEntries;

	int32 WriteIndex = 0;
	for (int32 ReadIndex = 0; ReadIndex < Decorations.Num(); ++ReadIndex)
	{
		const UObject* const Decoration = Decorations[ReadIndex].GetDecorationObject();
		if (Decoration && Decoration->HasAnyFlags(RF_Transient))
		{
			TransientEntries.Emplace(ReadIndex, MoveTemp(Decorations[ReadIndex]));
		}
		else
		{
			if (WriteIndex != ReadIndex)
			{
				Decorations[WriteIndex] = MoveTemp(Decorations[ReadIndex]);
			}
			++WriteIndex;
		}
	}
	Decorations.SetNum(WriteIndex);

	return TransientEntries;
}

TArray<UObject*> FMovieSceneDecorationContainer::RestoreTransientDecorations(TArray<TPair<int32, FMovieSceneDecorationEntry>>&& InEntries, const bool bInDropReloadedClasses)
{
	TArray<UObject*> DroppedDecorations;

	// Ascending order means every index before the one being inserted is already back in place
	for (TPair<int32, FMovieSceneDecorationEntry>& Entry : InEntries)
	{
		UObject* const Decoration = Entry.Value.GetDecorationObject();

		if (bInDropReloadedClasses)
		{
			const UClass* const DecorationClass = Decoration->GetClass();
			const bool bClassReloaded = Decorations.ContainsByPredicate([DecorationClass](const FMovieSceneDecorationEntry& InReloadedEntry)
				{
					const UObject* const ReloadedDecoration = InReloadedEntry.GetDecorationObject();
					return ReloadedDecoration && ReloadedDecoration->GetClass() == DecorationClass;
				});

			if (bClassReloaded)
			{
				DroppedDecorations.Add(Decoration);
				continue;
			}
		}

		Decorations.Insert(MoveTemp(Entry.Value), FMath::Min(Entry.Key, Decorations.Num()));
	}
	InEntries.Reset();

	return DroppedDecorations;
}

namespace UE::MovieScene::Private
{

/** Move every RF_Transient object out of InOutSet and into OutObjects */
static void ExtractTransientObjects(TSet<TObjectPtr<UObject>>& InOutSet, TArray<TObjectPtr<UObject>>& OutObjects)
{
	for (TSet<TObjectPtr<UObject>>::TIterator It = InOutSet.CreateIterator(); It; ++It)
	{
		if (*It && (*It)->HasAnyFlags(RF_Transient))
		{
			OutObjects.Add(*It);
			It.RemoveCurrent();
		}
	}
}

} // namespace UE::MovieScene::Private

void UMovieSceneDecorationContainerObject::Serialize(FArchive& Ar)
{
	using namespace UE::MovieScene::Private;

	// A transient decoration is session state. Saving one would only write an empty entry once the linker
	// nulls the reference, and recording one in an undo snapshot would drop or revive it on unrelated undos.
	// So keep these decorations, and their muted and disabled state, out of persistent and transacting saves,
	// and keep the live ones across a transacting load. MutedDecorations is a Transient property, but undo
	// snapshots still record it.
	const bool bExcludeTransientDecorations = Ar.IsTransacting() || (Ar.IsSaving() && Ar.IsPersistent());

	TArray<TPair<int32, FMovieSceneDecorationEntry>> TransientDecorations;
	TArray<TObjectPtr<UObject>> TransientMutedDecorations;
	TArray<TObjectPtr<UObject>> TransientDisabledDecorations;
	if (bExcludeTransientDecorations)
	{
		TransientDecorations = Decorations.ExtractTransientDecorations();
		ExtractTransientObjects(MutedDecorations, TransientMutedDecorations);
		ExtractTransientObjects(DisabledDecorations, TransientDisabledDecorations);
	}

	Super::Serialize(Ar);

	if (bExcludeTransientDecorations)
	{
		// After a transacting load the snapshot wins over a live decoration of the same class. Nothing is
		// notified, matching how undo already swaps decorations in and out.
		for (UObject* const DroppedDecoration : Decorations.RestoreTransientDecorations(MoveTemp(TransientDecorations), Ar.IsLoading()))
		{
			TransientMutedDecorations.Remove(DroppedDecoration);
			TransientDisabledDecorations.Remove(DroppedDecoration);
		}

		MutedDecorations.Append(TransientMutedDecorations);
		DisabledDecorations.Append(TransientDisabledDecorations);
	}

	// Remove null decorations for safety
	Decorations.RemoveNulls();

	// Clean up disabled set- remove entries for decorations that no longer exist
	if (Ar.IsLoading())
	{
		DisabledDecorations.Remove(nullptr);
	}
}

void UMovieSceneDecorationContainerObject::AddDecoration(UObject* const InDecoration)
{
	bool bAdded = false;

	Decorations.AddDecoration(InDecoration, this, [this, &bAdded](UObject* Decoration)
		{
			bAdded = true;
			this->OnDecorationAdded(Decoration);
		});

	if (bAdded)
	{
		MarkAsChanged();
	}
}

UObject* UMovieSceneDecorationContainerObject::GetOrCreateDecoration(const TSubclassOf<UObject>& InClass)
{
	bool bCreated = false;

	UObject* const Result = Decorations.GetOrCreateDecoration(InClass, this, [this, &bCreated](UObject* Decoration)
		{
			bCreated = true;
			this->OnDecorationAdded(Decoration);
		});

	if (bCreated)
	{
		MarkAsChanged();
	}

	return Result;
}

void UMovieSceneDecorationContainerObject::RemoveDecoration(const TSubclassOf<UObject>& InClass)
{
	bool bRemoved = false;

	Decorations.RemoveDecoration(InClass, [this, &bRemoved](UObject* Decoration)
		{
			bRemoved = true;
			MutedDecorations.Remove(Decoration);
			DisabledDecorations.Remove(Decoration);
			this->OnDecorationRemoved(Decoration);
		});

	if (bRemoved)
	{
		MarkAsChanged();
	}
}

bool UMovieSceneDecorationContainerObject::RemoveDecorationSection(UMovieSceneSection& Section)
{
	UObject* const Decoration = Section.GetOuter();
	IMovieSceneSectionProviderDecoration* const SectionProvider = Cast<IMovieSceneSectionProviderDecoration>(Decoration);
	if (!SectionProvider || Decoration->GetOuter() != this || !SectionProvider->GetSections().Contains(&Section))
	{
		return false;
	}

	SetFlags(RF_Transactional);
	Modify();
	if (SectionProvider->SupportsMultipleSections() && SectionProvider->GetSections().Num() > 1)
	{
		Decoration->SetFlags(RF_Transactional);
		Decoration->Modify();
		SectionProvider->RemoveSection(Section);
		if (UMovieSceneTrack* OuterTrack = Section.GetTypedOuter<UMovieSceneTrack>())
		{
			OuterTrack->Modify();
			OuterTrack->UpdateEasing();
		}
	}
	else
	{
		RemoveDecoration(Decoration->GetClass());
	}
	return true;
}

bool UMovieSceneDecorationContainerObject::IsDecorationMuted(const UObject* const InDecoration) const
{
	return MutedDecorations.Contains(InDecoration);
}

void UMovieSceneDecorationContainerObject::SetDecorationMuted(UObject* const InDecoration, const bool bInMuted)
{
	if (bInMuted)
	{
		if (MutedDecorations.Add(InDecoration).IsValidId())
		{
			MarkAsChanged();
		}
	}
	else
	{
		if (MutedDecorations.Remove(InDecoration) > 0)
		{
			MarkAsChanged();
		}
	}
}

bool UMovieSceneDecorationContainerObject::IsDecorationDisabled(const UObject* const InDecoration) const
{
	return DisabledDecorations.Contains(InDecoration);
}

void UMovieSceneDecorationContainerObject::SetDecorationDisabled(UObject* const InDecoration, const bool bInDisabled)
{
	const bool bCurrentlyDisabled = DisabledDecorations.Contains(InDecoration);
	if (bInDisabled == bCurrentlyDisabled)
	{
		return;
	}

	Modify();

	if (bInDisabled)
	{
		DisabledDecorations.Add(InDecoration);
	}
	else
	{
		DisabledDecorations.Remove(InDecoration);
	}

	MarkAsChanged();
}

bool UMovieSceneDecorationContainerObject::IsDecorationActive(const UObject* const InDecoration) const
{
	return !IsDecorationMuted(InDecoration) && !IsDecorationDisabled(InDecoration);
}

TArray<UObject*> UMovieSceneDecorationContainerObject::GetActiveDecorations() const
{
	TArray<UObject*> Result;
	Result.Reserve(Decorations.GetDecorationEntries().Num());
	Decorations.ForEachObjectDecoration([this, &Result](UObject* const InDecoration)
		{
			if (IsDecorationActive(InDecoration))
			{
				Result.Add(InDecoration);
			}
		});
	return Result;
}

void UMovieSceneDecorationContainerObject::ReconstructLifetimeDecorations(UMovieScene* const InMovieScene)
{
	Decorations.ForEachObjectDecoration([InMovieScene](UObject* const InDecoration)
		{
			if (IMovieSceneLifetimeDecoration* const Lifetime = Cast<IMovieSceneLifetimeDecoration>(InDecoration))
			{
				Lifetime->OnReconstruct(InMovieScene);
			}
		});
}

void UMovieSceneDecorationContainerObject::DestroyLifetimeDecorations(UMovieScene* const InMovieScene)
{
	Decorations.ForEachObjectDecoration([InMovieScene](UObject* const InDecoration)
		{
			if (IMovieSceneLifetimeDecoration* const Lifetime = Cast<IMovieSceneLifetimeDecoration>(InDecoration))
			{
				Lifetime->OnDestroy(InMovieScene);
			}
		});
}
