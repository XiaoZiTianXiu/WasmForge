// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"

#include "UAF/Attributes/EngineAttributes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AbstractSkeletonLabelCollection)

void FUAFLabelGuid::Regenerate()
{
	Guid = FGuid::NewGuid();
}

bool FUAFLabelGuid::IsValid() const
{
	return Guid.IsValid();
}

bool FUAFLabel::Serialize(FArchive& Ar)
{
	FUAFLabelGuid::StaticStruct()->SerializeItem(Ar, &Guid, nullptr);
	Ar << Label;
	Ar << TypePath;

	if (Ar.IsLoading())
	{			
		TypeStruct = Cast<UScriptStruct>(TypePath.ResolveObject());
	}

	return true;
}

FSoftObjectPath FUAFLabel::GetTypePath() const
{
	return TypePath;
}

TObjectPtr<const UScriptStruct> FUAFLabel::GetTypeStruct() const
{
	return TypeStruct;
}

void FUAFLabel::SetType(const UScriptStruct* InType)
{
	TypeStruct = InType;
	TypePath = InType ? FSoftObjectPath(InType) : FSoftObjectPath();
}

#if WITH_EDITOR

void UAbstractSkeletonLabelCollection::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	if (!Labels_DEPRECATED.IsEmpty())
	{
		check(TypedLabels.IsEmpty());
		for (FName OldLabel : Labels_DEPRECATED)
		{
			FUAFLabel NewLabel;
			NewLabel.Label = OldLabel;
			NewLabel.Guid.Regenerate();
			// We didn't have typed labels before so we have a make up a type to assign to old labels.
			NewLabel.SetType(FBoneTransformAnimationAttribute::StaticStruct());

			TypedLabels.Add(NewLabel);
		}

		Labels_DEPRECATED.Empty();
		(void)MarkPackageDirty();
	}
#endif
}

void UAbstractSkeletonLabelCollection::PostEditUndo()
{
	Super::PostEditUndo();

	OnLabelsChanged();
}

void UAbstractSkeletonLabelCollection::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
	
#if WITH_EDITOR
	if (!bDuplicateForPIE)
	{
		for (FUAFLabel& Label : TypedLabels)
		{
			Label.Guid.Regenerate();
		}
	}
#endif
}

#endif // WITH_EDITOR

bool UAbstractSkeletonLabelCollection::AddLabel(const FName InLabel, TNonNullPtr<const UScriptStruct> InType)
{
	if (HasLabel(InLabel))
	{
		return false;
	}

	Modify();
	
	FUAFLabel NewLabel;
	NewLabel.Label = InLabel;
	NewLabel.Guid.Regenerate();
	NewLabel.SetType(InType);
	
	TypedLabels.Add(NewLabel);
	OnLabelsChanged();
	
	return true;
}

#if WITH_EDITOR

bool UAbstractSkeletonLabelCollection::MoveLabelBefore(const FUAFLabelGuid LabelToMove, const FUAFLabelGuid ExistingLabel)
{
	if (!HasLabel(ExistingLabel))
	{
		return false;
	}

	Modify();
	
	int32 MovingLabelIndex = FindLabelIndex(LabelToMove);
	FUAFLabel MovingLabel = TypedLabels[MovingLabelIndex];
	TypedLabels.RemoveAt(FindLabelIndex(LabelToMove));
	
	const int32 ExistingLabelIndex = FindLabelIndex(ExistingLabel);
	TypedLabels.Insert(MovingLabel, ExistingLabelIndex);
	
	OnLabelsChanged();

	return true;
}

bool UAbstractSkeletonLabelCollection::MoveLabelAfter(const FUAFLabelGuid LabelToMove, const FUAFLabelGuid ExistingLabel)
{
	if (!HasLabel(ExistingLabel))
	{
		return false;
	}

	Modify();
	
	int32 MovingLabelIndex = FindLabelIndex(LabelToMove);
    FUAFLabel MovingLabel = TypedLabels[MovingLabelIndex];
    TypedLabels.RemoveAt(FindLabelIndex(LabelToMove));
	
	const int32 ExistingLabelIndex = FindLabelIndex(ExistingLabel);
	TypedLabels.Insert(MovingLabel, ExistingLabelIndex + 1);
	
	OnLabelsChanged();

	return true;
}

bool UAbstractSkeletonLabelCollection::SwapLabels(const FUAFLabelGuid LabelA, const FUAFLabelGuid LabelB)
{
	const int32 LabelAIndex = FindLabelIndex(LabelA);
	const int32 LabelBIndex = FindLabelIndex(LabelB);

	if (LabelAIndex == INDEX_NONE || LabelBIndex == INDEX_NONE)
	{
		return false;
	}

	Modify();
	TypedLabels.Swap(LabelAIndex, LabelBIndex);
	OnLabelsChanged();

	return true;
}

bool UAbstractSkeletonLabelCollection::RenameLabel(const FUAFLabelGuid Label, const FName NewLabel)
{
	const int32 OldLabelIndex = FindLabelIndex(Label);
	if (OldLabelIndex == INDEX_NONE)
	{
		return false;
	}

	if (HasLabel(NewLabel))
	{
		return false;
	}

	Modify();
	TypedLabels[OldLabelIndex].Label = NewLabel;
	OnLabelsChanged();

	return true;
}

bool UAbstractSkeletonLabelCollection::RemoveLabel(const FUAFLabelGuid InLabelGuid)
{
	const int32 LabelIndex = FindLabelIndex(InLabelGuid);
	if (LabelIndex == INDEX_NONE)
	{
		return false;
	}
	
	Modify();
	TypedLabels.RemoveAt(LabelIndex);
	OnLabelsChanged();
	
	return true;
}

bool UAbstractSkeletonLabelCollection::SetLabelType(const FUAFLabelGuid Label, const UScriptStruct* NewType)
{
	const int32 OldLabelIndex = FindLabelIndex(Label);
	if (OldLabelIndex == INDEX_NONE)
	{
		return false;
	}
	
	Modify();
	TypedLabels[OldLabelIndex].SetType(NewType);
	OnLabelsChanged();

	return true;
}

FDelegateHandle UAbstractSkeletonLabelCollection::RegisterOnLabelsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnLabelsChangedDelegate.Add(InDelegate);
}

bool UAbstractSkeletonLabelCollection::UnregisterOnLabelsChanged(const FDelegateHandle InHandle)
{
	return OnLabelsChangedDelegate.Remove(InHandle);
}

#endif // WITH_EDITOR

FName UAbstractSkeletonLabelCollection::FindLabelName(const FUAFLabelGuid InLabelGuid) const
{
	int32 LabelIndex = FindLabelIndex(InLabelGuid);
	return LabelIndex == INDEX_NONE ? NAME_None : TypedLabels[LabelIndex].Label;
}

const UScriptStruct* UAbstractSkeletonLabelCollection::FindLabelType(const FUAFLabelGuid InLabelGuid) const
{
	int32 LabelIndex = FindLabelIndex(InLabelGuid);
	return LabelIndex == INDEX_NONE ? nullptr : TypedLabels[LabelIndex].GetTypeStruct();
}

bool UAbstractSkeletonLabelCollection::HasLabel(FUAFLabelGuid InLabelGuid) const
{
	return TypedLabels.ContainsByPredicate([InLabelGuid](const FUAFLabel& LabelIt)
	{
		return LabelIt.Guid == InLabelGuid;
	});
}

bool UAbstractSkeletonLabelCollection::HasLabel(FName InLabelName) const
{
	return TypedLabels.ContainsByPredicate([InLabelName](const FUAFLabel& LabelIt)
	{
		return LabelIt.Label == InLabelName;
	});
}

TConstArrayView<FUAFLabel> UAbstractSkeletonLabelCollection::GetLabels() const
{
	return TypedLabels;
}

int32 UAbstractSkeletonLabelCollection::FindLabelIndex(FUAFLabelGuid InLabelGuid) const
{
	return TypedLabels.IndexOfByPredicate([InLabelGuid](const FUAFLabel& LabelIt)
	{
		return LabelIt.Guid == InLabelGuid;
	});
}

int32 UAbstractSkeletonLabelCollection::FindLabelIndex(FName InLabelName) const
{
	return TypedLabels.IndexOfByPredicate([InLabelName](const FUAFLabel& LabelIt)
	{
		return LabelIt.Label == InLabelName;
	});
}

void UAbstractSkeletonLabelCollection::OnLabelsChanged() const
{
#if WITH_EDITOR
	OnLabelsChangedDelegate.Broadcast();	
#endif // WITH_EDITOR
}

