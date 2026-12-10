// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeDepthPassListOwner.h"

#include "Components/CompositeDepthMeshComponent.h"
#include "Passes/CompositePassBase.h"
#include "UObject/Package.h"

FCompositeDepthPassListOwner::FCompositeDepthPassListOwner(const TWeakObjectPtr<UCompositeDepthMeshComponent>& InComponent)
	: Component(InComponent)
{
}

bool FCompositeDepthPassListOwner::IsObjectValid()
{
	return Component.IsValid();
}

TStrongObjectPtr<UObject> FCompositeDepthPassListOwner::GetObject()
{
	return Component.Pin();
}

bool FCompositeDepthPassListOwner::IsPassListPropertyName(const FName& InPropertyName)
{
	return InPropertyName == GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, DepthPasses);
}

bool FCompositeDepthPassListOwner::IsValidPassIndex(int32 InGroupIndex, int32 InPassIndex)
{
	if (InGroupIndex != INDEX_NONE) { return false; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	return Pinned.IsValid() && Pinned->DepthPasses.IsValidIndex(InPassIndex);
}

UCompositePassBase* FCompositeDepthPassListOwner::GetPass(int32 InGroupIndex, int32 InPassIndex)
{
	if (InGroupIndex != INDEX_NONE) { return nullptr; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	if (!Pinned.IsValid() || !Pinned->DepthPasses.IsValidIndex(InPassIndex)) { return nullptr; }
	return Pinned->DepthPasses[InPassIndex];
}

TArray<TObjectPtr<UCompositePassBase>>& FCompositeDepthPassListOwner::GetPassesForGroup(int32 InGroupIndex)
{
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	check(Pinned.IsValid());
	return Pinned->DepthPasses;
}

bool FCompositeDepthPassListOwner::CanAddPass(const UClass* InPassClass, int32 InGroupIndex, int32 InPassIndex) const
{
	if (InGroupIndex != INDEX_NONE) { return false; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	if (!Pinned.IsValid()) { return false; }

	return UCompositeDepthMeshComponent::IsDepthPassClassSupported(InPassClass);
}

int32 FCompositeDepthPassListOwner::AddPass(const UClass* InPassClass, int32 InGroupIndex, int32 InPassIndex)
{
	if (!CanAddPass(InPassClass, InGroupIndex, InPassIndex)) { return INDEX_NONE; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	if (!Pinned.IsValid()) { return INDEX_NONE; }

	const int32 ClampedIndex = FMath::Clamp(InPassIndex, 0, Pinned->DepthPasses.Num());

	Pinned->Modify();
	UCompositePassBase* NewPass = NewObject<UCompositePassBase>(Pinned.Get(), InPassClass, NAME_None, RF_Transactional);

	FProperty* Prop = GetPassListProperty();
	Pinned->PreEditChange(Prop);
	int32 NewIndex = Pinned->DepthPasses.Insert(NewPass, ClampedIndex);
	FPropertyChangedEvent Event(Prop, EPropertyChangeType::ArrayAdd);
	Pinned->PostEditChangeProperty(Event);
	return NewIndex;
}

TArray<int32> FCompositeDepthPassListOwner::CopyPasses(const TArray<UCompositePassBase*>& InPassesToCopy, int32 InGroupIndex, int32 InPassIndex)
{
	TArray<int32> Out;
	if (InGroupIndex != INDEX_NONE) { return Out; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	if (!Pinned.IsValid()) { return Out; }

	Pinned->Modify();

	FProperty* Prop = GetPassListProperty();
	Pinned->PreEditChange(Prop);

	int32 Dest = FMath::Clamp(InPassIndex, 0, Pinned->DepthPasses.Num());
	for (UCompositePassBase* Pass : InPassesToCopy)
	{
		if (!IsValid(Pass) || !CanAddPass(Pass->GetClass(), InGroupIndex, Dest))
		{
			continue;
		}
		UCompositePassBase* Copy = DuplicateObject(Pass, Pinned.Get());
		Copy->SetFlags(RF_Transactional);
		Out.Add(Pinned->DepthPasses.Insert(Copy, Dest));
		++Dest;
	}

	FPropertyChangedEvent Event(Prop, EPropertyChangeType::ArrayAdd);
	Pinned->PostEditChangeProperty(Event);
	return Out;
}

void FCompositeDepthPassListOwner::MovePass(int32 InSourceGroupIndex, int32 InSourcePassIndex, int32 InDestGroupIndex, int32 InDestPassIndex)
{
	if (InSourceGroupIndex != INDEX_NONE || InDestGroupIndex != INDEX_NONE) { return; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	if (!Pinned.IsValid()) { return; }
	if (!Pinned->DepthPasses.IsValidIndex(InSourcePassIndex)) { return; }

	Pinned->Modify();
	FProperty* Prop = GetPassListProperty();
	UCompositePassBase* Pass = Pinned->DepthPasses[InSourcePassIndex];

	// InDestPassIndex is a post-removal index: the caller (SCompositePassTree) adjusts for the shift caused by RemoveAt.
	Pinned->PreEditChange(Prop);
	Pinned->DepthPasses.RemoveAt(InSourcePassIndex);
	Pinned->DepthPasses.Insert(Pass, FMath::Clamp(InDestPassIndex, 0, Pinned->DepthPasses.Num()));

	FPropertyChangedEvent Event(Prop, EPropertyChangeType::ArrayMove);
	Pinned->PostEditChangeProperty(Event);
}

void FCompositeDepthPassListOwner::RemovePasses(int32 InGroupIndex, const TArray<int32>& InPassIndices)
{
	if (InGroupIndex != INDEX_NONE) { return; }
	TStrongObjectPtr<UCompositeDepthMeshComponent> Pinned = Component.Pin();
	if (!Pinned.IsValid()) { return; }

	Pinned->Modify();

	TArray<int32> Sorted = InPassIndices;
	Sorted.Sort();

	FProperty* Prop = GetPassListProperty();
	Pinned->PreEditChange(Prop);

	for (int32 i = Sorted.Num() - 1; i >= 0; --i)
	{
		if (!Pinned->DepthPasses.IsValidIndex(Sorted[i])) { continue; }
		TObjectPtr<UCompositePassBase>& PassToRemove = Pinned->DepthPasses[Sorted[i]];
		if (IsValid(PassToRemove))
		{
			PassToRemove->Modify();
			PassToRemove->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
		}
		Pinned->DepthPasses.RemoveAt(Sorted[i], EAllowShrinking::No);
	}

	Pinned->DepthPasses.Shrink();
	FPropertyChangedEvent Event(Prop, EPropertyChangeType::ArrayRemove);
	Pinned->PostEditChangeProperty(Event);
}

FProperty* FCompositeDepthPassListOwner::GetPassListProperty()
{
	return FindFProperty<FProperty>(UCompositeDepthMeshComponent::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, DepthPasses));
}
