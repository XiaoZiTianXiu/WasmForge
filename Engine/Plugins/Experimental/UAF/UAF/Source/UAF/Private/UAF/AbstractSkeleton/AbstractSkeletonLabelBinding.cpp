// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"

#include "Animation/Skeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AbstractSkeletonLabelBinding)

#if WITH_EDITOR

void UAbstractSkeletonLabelBinding::PostLoad()
{
	Super::PostLoad();

	FilterOrphanedBindings();

	RegisterSkeletonDelegates();
	RegisterLabelCollectionDelegates();
}

void UAbstractSkeletonLabelBinding::PreEditUndo()
{
	Super::PreEditUndo();

	UnregisterSkeletonDelegates();
	UnregisterLabelCollectionDelegates();
}

void UAbstractSkeletonLabelBinding::PostEditUndo()
{
	Super::PostEditUndo();

	RegisterSkeletonDelegates();
	RegisterLabelCollectionDelegates();

	OnBindingsChanged();
}

void UAbstractSkeletonLabelBinding::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	if (PropertyAboutToChange)
	{
		const FName PropertyName = PropertyAboutToChange->GetFName();

		if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonLabelBinding, Skeleton))
		{
			UnregisterSkeletonDelegates();
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonLabelBinding, LabelCollections))
		{
			UnregisterLabelCollectionDelegates();
		}
	}
}

void UAbstractSkeletonLabelBinding::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;

	// A redirect (reference replacement after an Advanced Copy or a consolidation) keeps the bindings: they still describe the same
	// labels, now on the redirected collection or skeleton. Only an edit of these properties clears them.
	const bool bRedirected = PropertyChangedEvent.ChangeType == EPropertyChangeType::Redirected;

	if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonLabelBinding, Skeleton))
	{
		if (!bRedirected)
		{
			// TODO: We should try keep the existing bindings instead of always clearing them
			ClearBindings();
		}
		RegisterSkeletonDelegates();
		OnSkeletonChanged();
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonLabelBinding, LabelCollections))
	{
		if (!bRedirected)
		{
			ClearBindings();
		}
		RegisterLabelCollectionDelegates();
	}
}

#endif // WITH_EDITOR

bool UAbstractSkeletonLabelBinding::BindAttribute(const FUAFLabelReference InLabel, const FName AttributeName)
{
	if (IsLabelBound(InLabel))
	{
		return false;
	}
	
	Modify();
	
	FAbstractSkeleton_LabelBinding& NewBinding = LabelBindings.AddDefaulted_GetRef();
	NewBinding.AttributeName = AttributeName;
	NewBinding.Label = InLabel;

	OnBindingsChanged();
	
	return true;
}

#if WITH_EDITOR

bool UAbstractSkeletonLabelBinding::UnbindAttribute(const FUAFLabelReference InLabel)
{
	if (!IsLabelBound(InLabel))
	{
		return false;
	}
	
	Modify();
	
	int32 BindingIndex = FindBindingIndex(InLabel);
	check(BindingIndex != INDEX_NONE);

	LabelBindings.RemoveAt(BindingIndex);
	OnBindingsChanged();
	
	return true;
}

bool UAbstractSkeletonLabelBinding::AddLabelCollection(const TNonNullPtr<UAbstractSkeletonLabelCollection> InCollection)
{
	if (LabelCollections.Contains(InCollection))
	{
		return false;
	}
	
	Modify();
	
	LabelCollections.Add(InCollection);
	
	FDelegateHandle Handle = InCollection->RegisterOnLabelsChanged(FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &UAbstractSkeletonLabelBinding::OnLabelCollectionsChanged));
	OnLabelBindingChangedDelegates.Add(Handle);
	
	OnBindingsChanged();
	return true;
}

bool UAbstractSkeletonLabelBinding::RemoveLabelCollection(const TNonNullPtr<UAbstractSkeletonLabelCollection> InCollection)
{
	Modify();

	const int32 LabelCollectionIndex = LabelCollections.IndexOfByKey(InCollection);
	if (LabelCollectionIndex == INDEX_NONE)
	{
		return false;
	}

	UAbstractSkeletonLabelCollection* LabelCollection = LabelCollections[LabelCollectionIndex];
	FDelegateHandle Handle = OnLabelBindingChangedDelegates[LabelCollectionIndex];
	LabelCollection->UnregisterOnLabelsChanged(Handle);
	
	LabelCollections.RemoveAt(LabelCollectionIndex);
	OnLabelBindingChangedDelegates.RemoveAt(LabelCollectionIndex);

	LabelBindings.RemoveAll([InCollection](const FAbstractSkeleton_LabelBinding& InBinding)
	{
		return InBinding.Label.LabelCollection == InCollection.Get();
	});

	OnBindingsChanged();
	return true;
}

#endif // WITH_EDITOR

bool UAbstractSkeletonLabelBinding::SetSkeleton(const TObjectPtr<USkeleton> InSkeleton)
{
	if (InSkeleton == Skeleton)
	{
		return false;
	}

#if WITH_EDITOR
	UnregisterSkeletonDelegates();
#endif
	
	Modify();
	Skeleton = InSkeleton;
	ClearBindings();

#if WITH_EDITOR
	RegisterSkeletonDelegates();
#endif
	
	return true;
}

bool UAbstractSkeletonLabelBinding::IsLabelBound(const FUAFLabelReference InLabel) const
{
	return LabelBindings.ContainsByPredicate([&](const FAbstractSkeleton_LabelBinding& Binding)
	{
		return Binding.Label == InLabel;
	});
}

TConstArrayView<FAbstractSkeleton_LabelBinding> UAbstractSkeletonLabelBinding::GetLabelBindings() const
{
	return LabelBindings;
}

TObjectPtr<USkeleton> UAbstractSkeletonLabelBinding::GetSkeleton() const
{
	return Skeleton;
}

TConstArrayView<TObjectPtr<UAbstractSkeletonLabelCollection>> UAbstractSkeletonLabelBinding::GetLabelCollections() const
{
	return LabelCollections;
}

#if WITH_EDITOR

void UAbstractSkeletonLabelBinding::RegisterSkeletonDelegates()
{
	if (Skeleton)
	{
		Skeleton->RegisterOnSkeletonHierarchyChanged(USkeleton::FOnSkeletonHierarchyChanged::CreateUObject(this, &UAbstractSkeletonLabelBinding::OnSkeletonChanged));
		Skeleton->RegisterOnReferenceSkeletonChanged(USkeleton::FOnReferenceSkeletonChanged::CreateUObject(this, &UAbstractSkeletonLabelBinding::OnSkeletonChanged));
	}
}

void UAbstractSkeletonLabelBinding::UnregisterSkeletonDelegates()
{
	if (Skeleton)
	{
		Skeleton->UnregisterOnSkeletonHierarchyChanged(this);
		Skeleton->UnregisterOnReferenceSkeletonChanged(this);
	}
}

void UAbstractSkeletonLabelBinding::RegisterLabelCollectionDelegates()
{
	check(OnLabelBindingChangedDelegates.Num() == 0);
	OnLabelBindingChangedDelegates.Reserve(LabelCollections.Num());
	
	for (UAbstractSkeletonLabelCollection* LabelCollection : LabelCollections)
	{
		FDelegateHandle Handle = LabelCollection
			? LabelCollection->RegisterOnLabelsChanged(FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &UAbstractSkeletonLabelBinding::OnLabelCollectionsChanged))
			: FDelegateHandle();
		OnLabelBindingChangedDelegates.Add(Handle);
	}
}

void UAbstractSkeletonLabelBinding::UnregisterLabelCollectionDelegates()
{
	check(OnLabelBindingChangedDelegates.Num() == LabelCollections.Num());
	
	for (int32 LabelCollectionIndex = 0; LabelCollectionIndex < LabelCollections.Num(); ++LabelCollectionIndex)
	{
		UAbstractSkeletonLabelCollection* LabelCollection = LabelCollections[LabelCollectionIndex];
		FDelegateHandle Handle = OnLabelBindingChangedDelegates[LabelCollectionIndex];
		if (LabelCollection)
		{
			LabelCollection->UnregisterOnLabelsChanged(Handle);
		}
	}

	OnLabelBindingChangedDelegates.Reset();
}

FDelegateHandle UAbstractSkeletonLabelBinding::RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnBindingsChangedDelegate.Add(InDelegate);
}

bool UAbstractSkeletonLabelBinding::UnregisterOnBindingsChanged(const FDelegateHandle InHandle)
{
	return OnBindingsChangedDelegate.Remove(InHandle);
}

FDelegateHandle UAbstractSkeletonLabelBinding::RegisterOnSkeletonChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnSkeletonChangedDelegate.Add(InDelegate);
}

bool UAbstractSkeletonLabelBinding::UnregisterOnSkeletonChanged(const FDelegateHandle InHandle)
{
	return OnSkeletonChangedDelegate.Remove(InHandle);
}

#endif // WITH_EDITOR

void UAbstractSkeletonLabelBinding::ClearBindings()
{
	LabelBindings.Empty();

	OnBindingsChanged();
}

void UAbstractSkeletonLabelBinding::OnBindingsChanged() const
{
#if WITH_EDITOR
	// Notify external listeners a change has been made
	OnBindingsChangedDelegate.Broadcast();
#endif
}

TOptional<FAbstractSkeleton_LabelBinding> UAbstractSkeletonLabelBinding::FindBinding(const FUAFLabelReference InLabel) const
{
	const FAbstractSkeleton_LabelBinding* Binding = LabelBindings.FindByPredicate([InLabel](const FAbstractSkeleton_LabelBinding& Binding)
	{
		return Binding.Label == InLabel;
	});
	
	return Binding ? TOptional<FAbstractSkeleton_LabelBinding>(*Binding) : NullOpt;
}

int32 UAbstractSkeletonLabelBinding::FindBindingIndex(const FUAFLabelReference InLabel)
{
	return LabelBindings.IndexOfByPredicate([InLabel](const FAbstractSkeleton_LabelBinding& Binding)
	{
		return Binding.Label == InLabel;
	});
}

FName UAbstractSkeletonLabelBinding::ResolveAttributeName(const FUAFLabelReference InLabel) const
{
	const TOptional<FAbstractSkeleton_LabelBinding> Binding = FindBinding(InLabel);
	return Binding.IsSet() ? Binding->AttributeName : NAME_None;
}

#if WITH_EDITOR

void UAbstractSkeletonLabelBinding::OnSkeletonChanged() const
{
	// Notify external listeners a change has been made
	OnSkeletonChangedDelegate.Broadcast();
}

void UAbstractSkeletonLabelBinding::FilterOrphanedBindings()
{
	LabelBindings.RemoveAll([](const FAbstractSkeleton_LabelBinding& Binding)
		{
			return !Binding.Label.LabelCollection || !Binding.Label.LabelCollection->HasLabel(Binding.Label.LabelGuid);
		});
	
	OnBindingsChanged();
}

void UAbstractSkeletonLabelBinding::OnLabelCollectionsChanged()
{
	Modify();
	FilterOrphanedBindings();
}

#endif
