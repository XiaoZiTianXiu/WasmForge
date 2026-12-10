// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/BlendMask/UAFAbstractBlendMask.h"

#include "Animation/AnimRootMotionProvider.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/AttributeBindingIndex.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/BlendMask/PerValueWeightUtils.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#if WITH_EDITOR

void UUAFAbstractBlendMask::PostLoad()
{
	Super::PostLoad();

	RegisterSetCollectionDelegates();
	RefreshSetWeights();
}

void UUAFAbstractBlendMask::PreEditUndo()
{
	// The set collection we're bound to may about to change so should unregister just in case.
	UnregisterSetCollectionDelegates();
}

void UUAFAbstractBlendMask::PostEditUndo()
{
	RegisterSetCollectionDelegates();
	
	// The weight change may have been undone so we should broadcast just in case.
	OnWeightsChangedDelegates.Broadcast();
}

void UUAFAbstractBlendMask::PreEditChange(FProperty* PropertyAboutToChange)
{
	if (PropertyAboutToChange)
	{
		if (PropertyAboutToChange->GetFName() == GET_MEMBER_NAME_CHECKED(UUAFAbstractBlendMask, SetCollection))
		{
			UnregisterSetCollectionDelegates();
		}
	}
}

void UUAFAbstractBlendMask::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UUAFAbstractBlendMask, SetCollection))
	{
		RegisterSetCollectionDelegates();
	}
}

#endif // WITH_EDITOR

void UUAFAbstractBlendMask::PopulateWeightsBundle(UE::UAF::FValueBundle& PerValueWeights) const
{
	using namespace UE::UAF;
	
	const FNamedSetSchema& ActiveNamedSet = PerValueWeights.GetNamedSet();

	// Assign all attributes in our active named set a weight of 1.0f
	for (FNamedSetSchema::FTypedSetIterator ActiveTypedSetIt = ActiveNamedSet.CreateTypedSetIterator(); ActiveTypedSetIt; ++ActiveTypedSetIt)
	{
		FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo(ActiveTypedSetIt->GetType(), FFloatAnimationAttribute::StaticStruct());

		TBoundValueMap<FFloatAnimationAttribute>* WeightsMap = PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(MappingKey);
		WeightsMap->FillWithValue(FFloatAnimationAttribute{ 1.0f });
	}

	const UUAFAttributeSchema* Schema = ActiveNamedSet.GetAttributeSchema();
	bool bIsRootMotionInWeightedSet = false;

	// Read the mask weight assigned to each named set and apply that to the attributes inside
	if (SetCollection)
	{
		for (const FUAFNamedSetWeight& SetWeight : GetSetWeights())
		{
			const FName SetName = SetCollection->FindSetName(SetWeight.SetGuid);

			// TODO: Should be GUID lookupable
			const FNamedSetSchema* SourceNamedSet = Schema->FindNamedSet(SetName);
			if (SourceNamedSet == nullptr)
			{
				// The set topology inside loaded mask assets should always match the set collection they're bound to
				continue;
			}

			if (const FTypedSetSchema* SourceTransforms = SourceNamedSet->FindTypedSet<FTransformAnimationAttribute>())
			{
				bIsRootMotionInWeightedSet |= SourceTransforms->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName).IsValid();
			}

			for (auto SourceTypedSetIt = SourceNamedSet->CreateTypedSetIterator(); SourceTypedSetIt; ++SourceTypedSetIt)
			{
				FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo(SourceTypedSetIt->GetType(), FFloatAnimationAttribute::StaticStruct());

				const FTypedSetSchema* ActiveTypedSet = ActiveNamedSet.FindTypedSet(SourceTypedSetIt->GetType());
				if (!ensure(ActiveTypedSet != nullptr))
				{
					continue;
				}

				TBoundValueMap<FFloatAnimationAttribute>* WeightsMap = PerValueWeights.GetBoundValueMaps().Find<FFloatAnimationAttribute>(MappingKey);
				if (!ensure(WeightsMap))
				{
					continue;
				}

				for (int32 AttributeIndex = 0; AttributeIndex < SourceTypedSetIt->Num(); ++AttributeIndex)
				{
					const FAttributeSetIndex SourceSetIndex(AttributeIndex);
					const FAttributeBindingIndex BindingIndex = SourceTypedSetIt->GetBindingIndex(SourceSetIndex);
					const FAttributeSetIndex ActiveSetIndex = ActiveTypedSet->GetIndex(BindingIndex);
				
					if (ActiveSetIndex.IsValid())
					{
						WeightsMap->SetValue(ActiveSetIndex, FFloatAnimationAttribute{ SetWeight.Weight });
					}
				}
			}
		}
	}

	// Root motion follows the root bone like it does in the bone hierarchy, unless a named set gives it its own weight
	if (!bIsRootMotionInWeightedSet)
	{
		SetRootMotionWeightFromRootBone(PerValueWeights);
	}
}

TObjectPtr<UAbstractSkeletonSetCollection> UUAFAbstractBlendMask::GetSetCollection() const
{
	return SetCollection;
}

TConstArrayView<FUAFNamedSetWeight> UUAFAbstractBlendMask::GetSetWeights() const
{
	return SetWeights;
}

const FUAFNamedSetWeight* UUAFAbstractBlendMask::FindSetWeight(const FUAFSetGuid& InSetGuid) const
{
	return SetWeights.FindByPredicate([InSetGuid](const FUAFNamedSetWeight& ExistingSetWeight)
	{
		return ExistingSetWeight.SetGuid == InSetGuid;
	});
}

FUAFNamedSetWeight* UUAFAbstractBlendMask::FindSetWeight(const FUAFSetGuid& InSetGuid)
{
	return SetWeights.FindByPredicate([InSetGuid](const FUAFNamedSetWeight& ExistingSetWeight)
	{
		return ExistingSetWeight.SetGuid == InSetGuid;
	});
}

#if WITH_EDITOR

void UUAFAbstractBlendMask::SetSetCollection(TNonNullPtr<UAbstractSkeletonSetCollection> InSetCollection)
{
	if (SetCollection != InSetCollection)
	{
		Modify();

		UnregisterSetCollectionDelegates();

		SetCollection = InSetCollection;
		HandleSetsChanged();

		RegisterSetCollectionDelegates();
	}
}

bool UUAFAbstractBlendMask::SetSetIsOverridden(const FUAFSetGuid& InSetGuid, bool bIsOverridden)
{
	Modify();

	if (FUAFNamedSetWeight* SetWeight = FindSetWeight(InSetGuid))
	{
		SetWeight->bIsOverridden = bIsOverridden;
		HandleWeightsChanged();
		return true;
	}

	return false;
}

bool UUAFAbstractBlendMask::SetSetWeight(const FUAFSetGuid& InSetGuid, TOptional<float> InSetWeight)
{
	Modify();

	FUAFNamedSetWeight* SetWeight = FindSetWeight(InSetGuid);
	if (!SetWeight)
	{
		return false;
	}

	if (InSetWeight.IsSet())
	{
		SetWeight->bIsOverridden = true;
		SetWeight->Weight = InSetWeight.GetValue();
	}
	else
	{
		SetWeight->bIsOverridden = false;
		SetWeight->Weight = 0.0f; // Will inherit parent once RefreshSetWeights is called
	}

	HandleWeightsChanged();
	
	return true;
}

FDelegateHandle UUAFAbstractBlendMask::RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnSetsChangedDelegates.Add(InDelegate);
}

bool UUAFAbstractBlendMask::UnregisterOnSetsChanged(const FDelegateHandle InHandle)
{
	return OnSetsChangedDelegates.Remove(InHandle);
}

FDelegateHandle UUAFAbstractBlendMask::RegisterOnWeightsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnWeightsChangedDelegates.Add(InDelegate);
}

bool UUAFAbstractBlendMask::UnregisterOnWeightsChanged(const FDelegateHandle InHandle)
{
	return OnWeightsChangedDelegates.Remove(InHandle);
}

#endif // WITH_EDITOR

#if WITH_EDITOR

void UUAFAbstractBlendMask::RegisterSetCollectionDelegates()
{
	if (SetCollection)
	{
		check(!SetCollectionSetsChangedHandle.IsValid());
		
		SetCollectionSetsChangedHandle = SetCollection->RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &UUAFAbstractBlendMask::HandleSetsChanged));
	}	
}

void UUAFAbstractBlendMask::UnregisterSetCollectionDelegates()
{
	if (SetCollection)
	{
		check(SetCollectionSetsChangedHandle.IsValid());
		
		SetCollection->UnregisterOnSetsChanged(SetCollectionSetsChangedHandle);
		SetCollectionSetsChangedHandle.Reset();
	}
}

void UUAFAbstractBlendMask::HandleWeightsChanged()
{
	RefreshSetWeights();
	OnWeightsChangedDelegates.Broadcast();
}

void UUAFAbstractBlendMask::HandleSetsChanged()
{
	RefreshSetWeights();
	OnSetsChangedDelegates.Broadcast();
}

void UUAFAbstractBlendMask::RefreshSetWeights()
{
	Modify();
	
	if (SetCollection)
	{
		TArray<FUAFNamedSetWeight> NewSetWeights;
	
		// Fill NewSetWeights with the new set hierarchy with dummy data
		for (const FUAFSet& Set : SetCollection->GetSetHierarchy())
		{
			FUAFNamedSetWeight& SetWeight = NewSetWeights.AddDefaulted_GetRef();
			SetWeight.SetGuid = Set.Guid;
			SetWeight.ParentSetGuid = Set.ParentGuid;
			SetWeight.Weight = 0.0f;
		}
		
		// Copy over old overridden values
		for (const FUAFNamedSetWeight& Set : SetWeights)
		{
			FUAFNamedSetWeight* NewSetWeight = NewSetWeights.FindByPredicate([Set](const FUAFNamedSetWeight& InSetWeight)
			{
				return InSetWeight.SetGuid == Set.SetGuid;
			});
			
			if (NewSetWeight)
			{
				NewSetWeight->bIsOverridden = Set.bIsOverridden;
				NewSetWeight->Weight = Set.Weight;
			}
		}
		
		// Set non-overridden values by cascading overridden values from parents to children
		for (FUAFNamedSetWeight& Set : NewSetWeights)
		{
			if (Set.bIsOverridden)
			{
				// This set has an explicit overridden weight, don't change it
				continue;
			}
		
			if (!Set.ParentSetGuid.IsValid())
			{
				// Root sets must have a defined value
				Set.bIsOverridden = true;

				FUAFNamedSetWeight* ExistingSetWeight = FindSetWeight(Set.SetGuid);
				Set.Weight = ExistingSetWeight ? ExistingSetWeight->Weight : 0.0f;
				continue;
			}
			
			FUAFNamedSetWeight* ParentSetWeight = &Set;
			while (ParentSetWeight && ParentSetWeight->ParentSetGuid.IsValid() && !ParentSetWeight->bIsOverridden)
			{
				ParentSetWeight = NewSetWeights.FindByPredicate([ParentSetWeight](const FUAFNamedSetWeight& InSetWeight)
				{
					return InSetWeight.SetGuid == ParentSetWeight->ParentSetGuid;
				});
			}
			
			check(ParentSetWeight);
			Set.Weight = ParentSetWeight->Weight;
		}
		
	
		SetWeights = NewSetWeights;
	}
}

#endif // WITH_EDITOR