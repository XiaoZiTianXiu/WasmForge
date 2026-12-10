// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositePlatePassListOwner.h"

#include "CompositeEditorUtils.h"
#include "PropertyEditorUtils.h"
#include "Layers/CompositeLayerPlate.h"
#include "UObject/Package.h"

bool FCompositePlatePassListOwner::IsObjectValid()
{
	return Plate.IsValid();
}

TStrongObjectPtr<UObject> FCompositePlatePassListOwner::GetObject()
{
	return Plate.Pin();
}

bool FCompositePlatePassListOwner::IsPassListPropertyName(const FName& InPropertyName)
{
	return InPropertyName == GET_MEMBER_NAME_CHECKED(UCompositeLayerPlate, MediaPasses);
}

bool FCompositePlatePassListOwner::IsValidPassIndex(int32 InGroupIndex, int32 InPassIndex)
{
	if (InGroupIndex != INDEX_NONE)
	{
		return false;
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	return PinnedPlate.IsValid() && PinnedPlate->MediaPasses.IsValidIndex(InPassIndex);
}

UCompositePassBase* FCompositePlatePassListOwner::GetPass(int32 InGroupIndex, int32 InPassIndex)
{
	if (InGroupIndex != INDEX_NONE)
	{
		return nullptr;
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	if (!PinnedPlate.IsValid() || !PinnedPlate->MediaPasses.IsValidIndex(InPassIndex))
	{
		return nullptr;
	}

	return PinnedPlate->MediaPasses[InPassIndex];
}

TArray<TObjectPtr<UCompositePassBase>>& FCompositePlatePassListOwner::GetPassesForGroup(int32 InGroupIndex)
{
	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	check(PinnedPlate.IsValid());
	return PinnedPlate->MediaPasses;
}

FText FCompositePlatePassListOwner::GetGroupToolTip(int32 InGroupIndex)
{
	// Surface the documentation comment authored on the plate's media-pass property.
	if (const FProperty* PassListProperty = GetPassListProperty())
	{
		return PassListProperty->GetToolTipText();
	}

	return FText::GetEmpty();
}

bool FCompositePlatePassListOwner::CanAddPass(const UClass* InPassClass, int32 InGroupIndex, int32 InPassIndex) const
{
	if (InGroupIndex != INDEX_NONE)
	{
		return false;
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	if (!PinnedPlate.IsValid())
	{
		return false;
	}

	FProperty* PassListProperty = GetPassListProperty();

	TArray<const UClass*> AllowedClassFilters;
	TArray<const UClass*> DisallowedClassFilters;
	PropertyEditorUtils::GetAllowedAndDisallowedClasses({ PinnedPlate.Get() }, *PassListProperty, AllowedClassFilters, DisallowedClassFilters, false);

	// Class filters cover subclasses too, e.g. a Blueprint subclass of a disallowed pass
	auto IsClassOrSubclass = [InPassClass](const UClass* InFilterClass) { return InPassClass->IsChildOf(InFilterClass); };
	const bool bIsAllowed = AllowedClassFilters.IsEmpty() || AllowedClassFilters.ContainsByPredicate(IsClassOrSubclass);
	const bool bIsDisallowed = DisallowedClassFilters.ContainsByPredicate(IsClassOrSubclass);

	return bIsAllowed && !bIsDisallowed;
}

int32 FCompositePlatePassListOwner::AddPass(const UClass* InPassClass, int32 InGroupIndex, int32 InPassIndex)
{
	if (InGroupIndex != INDEX_NONE)
	{
		return INDEX_NONE;
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	if (!PinnedPlate.IsValid())
	{
		return INDEX_NONE;
	}

	const int32 ClampedIndex = FMath::Clamp(InPassIndex, 0, PinnedPlate->MediaPasses.Num());

	PinnedPlate->Modify();
	UCompositePassBase* NewPass = NewObject<UCompositePassBase>(PinnedPlate.Get(), InPassClass, NAME_None, RF_Transactional);

	FProperty* PassListProperty = GetPassListProperty();
	PinnedPlate->PreEditChange(PassListProperty);

	const int32 NewPassIndex = PinnedPlate->MediaPasses.Insert(NewPass, ClampedIndex);

	FPropertyChangedEvent PropertyChangedEvent(PassListProperty, EPropertyChangeType::ArrayAdd);
	PinnedPlate->PostEditChangeProperty(PropertyChangedEvent);

	return NewPassIndex;
}

TArray<int32> FCompositePlatePassListOwner::CopyPasses(const TArray<UCompositePassBase*>& InPassesToCopy, int32 InGroupIndex, int32 InPassIndex)
{
	if (InGroupIndex != INDEX_NONE)
	{
		return {};
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	if (!PinnedPlate.IsValid())
	{
		return {};
	}

	return UE::CompositeEditor::Private::CopyPasses(
		*PinnedPlate, GetPassListProperty(), PinnedPlate->MediaPasses, InPassesToCopy, InPassIndex);
}

void FCompositePlatePassListOwner::MovePass(int32 InSourceGroupIndex, int32 InSourcePassIndex, int32 InDestGroupIndex, int32 InDestPassIndex)
{
	if (InSourceGroupIndex != INDEX_NONE || InDestGroupIndex != INDEX_NONE)
	{
		return;
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	if (!PinnedPlate.IsValid() || !PinnedPlate->MediaPasses.IsValidIndex(InSourcePassIndex))
	{
		return;
	}

	PinnedPlate->Modify();

	FProperty* PassListProperty = GetPassListProperty();
	UCompositePassBase* Pass = PinnedPlate->MediaPasses[InSourcePassIndex];

	// InDestPassIndex is a post-removal index: the caller (SCompositePassTree) adjusts for the shift caused by RemoveAt
	PinnedPlate->PreEditChange(PassListProperty);
	PinnedPlate->MediaPasses.RemoveAt(InSourcePassIndex);
	PinnedPlate->MediaPasses.Insert(Pass, FMath::Clamp(InDestPassIndex, 0, PinnedPlate->MediaPasses.Num()));

	FPropertyChangedEvent PropertyChangedEvent(PassListProperty, EPropertyChangeType::ArrayMove);
	PinnedPlate->PostEditChangeProperty(PropertyChangedEvent);
}

void FCompositePlatePassListOwner::RemovePasses(int32 InGroupIndex, const TArray<int32>& InPassIndices)
{
	if (InGroupIndex != INDEX_NONE)
	{
		return;
	}

	TStrongObjectPtr<UCompositeLayerPlate> PinnedPlate = Plate.Pin();
	if (!PinnedPlate.IsValid())
	{
		return;
	}

	PinnedPlate->Modify();

	// Delete the passes in reverse order so that indices don't get messed up as we delete
	TArray<int32> SortedPassIndices = InPassIndices;
	SortedPassIndices.Sort();

	FProperty* PassListProperty = GetPassListProperty();
	PinnedPlate->PreEditChange(PassListProperty);

	for (int32 Index = SortedPassIndices.Num() - 1; Index >= 0; --Index)
	{
		const int32 PassIndex = SortedPassIndices[Index];
		if (!PinnedPlate->MediaPasses.IsValidIndex(PassIndex))
		{
			continue;
		}

		// Here we replicate details panels instanced property array removal code.
		// The removed instanced pass objects must be moved to the transient package.
		TObjectPtr<UCompositePassBase>& PassToRemove = PinnedPlate->MediaPasses[PassIndex];
		if (IsValid(PassToRemove))
		{
			PassToRemove->Modify();
			PassToRemove->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
		}

		PinnedPlate->MediaPasses.RemoveAt(PassIndex, EAllowShrinking::No);
	}

	PinnedPlate->MediaPasses.Shrink();

	FPropertyChangedEvent PropertyChangedEvent(PassListProperty, EPropertyChangeType::ArrayRemove);
	PinnedPlate->PostEditChangeProperty(PropertyChangedEvent);
}

FProperty* FCompositePlatePassListOwner::GetPassListProperty()
{
	return FindFProperty<FProperty>(UCompositeLayerPlate::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeLayerPlate, MediaPasses));
}
