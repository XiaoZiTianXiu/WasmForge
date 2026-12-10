// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnvironmentQuery/Generators/EnvQueryGenerator_Composite.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Point.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EnvQueryGenerator_Composite)

#define LOCTEXT_NAMESPACE "EnvQueryGenerator"

UEnvQueryGenerator_Composite::UEnvQueryGenerator_Composite(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	ItemType = UEnvQueryItemType_Point::StaticClass();
	bHasMatchingItemType = true;
}

void UEnvQueryGenerator_Composite::GenerateItems(FEnvQueryInstance& QueryInstance) const 
{
	if (bHasMatchingItemType)
	{
		for (int32 Idx = 0; Idx < Generators.Num(); Idx++)
		{
			if (Generators[Idx])
			{
				FScopeCycleCounterUObject GeneratorScope(Generators[Idx]);
				Generators[Idx]->GenerateItems(QueryInstance);
				ensureMsgf(!Generators[Idx]->IsCurrentlyRunningAsync(), TEXT("Composite Generators do not yet support asynchronous processing."));
			}
		}
	}
}

FText UEnvQueryGenerator_Composite::GetDescriptionTitle() const
{
	FText Desc = Super::GetDescriptionTitle();
	for (int32 Idx = 0; Idx < Generators.Num(); Idx++)
	{
		if (Generators[Idx])
		{
			Desc = FText::Format(LOCTEXT("DescTitleExtention", "{0}\n  {1}"), Desc, Generators[Idx]->GetDescriptionTitle());
		}
	}

	return Desc;
};

bool UEnvQueryGenerator_Composite::IsValidGenerator() const
{
	if (!Super::IsValidGenerator() || Generators.Num() == 0)
	{
		return false;
	}

	bool bValid = true;
	for (const UEnvQueryGenerator* Generator : Generators)
	{
		if (Generator == nullptr || !Generator->IsValidGenerator())
		{
			bValid = false;
			break;
		}
	}

	return bValid;
}

void UEnvQueryGenerator_Composite::VerifyItemTypes()
{
	TSubclassOf<UEnvQueryItemType> CommonItemType = nullptr;
	bHasMatchingItemType = true;

	if (bAllowDifferentItemTypes)
	{
		// ignore safety and force user specified item type
		// REQUIRES proper memory layout between forced type and ALL item types used by child generators
		// this is advanced option and will NOT be validated!

		CommonItemType = ForcedItemType;
		bHasMatchingItemType = (ForcedItemType != nullptr);
	}
	else
	{
		for (int32 Idx = 0; Idx < Generators.Num(); Idx++)
		{
			if (Generators[Idx])
			{
				checkf(!Generators[Idx]->CanRunAsync(), TEXT("Async Generators such as [%s] are not supported members of Composite Generators."), *Generators[Idx]->GetName())

				if (CommonItemType)
				{
					if (CommonItemType != Generators[Idx]->ItemType)
					{
						bHasMatchingItemType = false;
						break;
					}
				}
				else
				{
					CommonItemType = Generators[Idx]->ItemType;
				}
			}
		}
	}

	if (bHasMatchingItemType)
	{
		ItemType = CommonItemType;
	}
	else
	{
		// any type will do, generator is not allowed to create items anyway
		ItemType = UEnvQueryItemType_Point::StaticClass();
	}
}

#if WITH_EDITOR
namespace UE::AI::EQS::Private
{
	/**
	 * The EQS editor verifies the item types when it rebuilds the query graph. A composite edited anywhere else (scripts,
	 * other tools) or saved before its generators were set keeps the item type it had with no generators, and generates nothing.
	 * Nested composites are verified first, since a composite takes its children's item types. VerifyItemTypes asserts on async
	 * child generators, so those are left for the editor to report.
	 */
	bool VerifyCompositeItemTypesIfSupported(UEnvQueryGenerator_Composite& Composite, int32 Depth = 0)
	{
		// Composites form a tree of instanced generators; the limit only stops a corrupt cyclic setup.
		constexpr int32 MaxNestingDepth = 32;
		if (Depth > MaxNestingDepth)
		{
			return false;
		}
		for (UEnvQueryGenerator* Generator : Composite.Generators)
		{
			// On load a child's PostLoad can still be pending, and some generators settle their item type there. Nested composites
			// are verified by the recursion below, under the depth limit, rather than through their own PostLoad.
			if (Generator && !Generator->IsA<UEnvQueryGenerator_Composite>())
			{
				Generator->ConditionalPostLoad();
			}
			if (Generator && Generator->CanRunAsync())
			{
				return false;
			}
			if (UEnvQueryGenerator_Composite* NestedComposite = Cast<UEnvQueryGenerator_Composite>(Generator))
			{
				if (!VerifyCompositeItemTypesIfSupported(*NestedComposite, Depth + 1))
				{
					return false;
				}
			}
		}
		Composite.VerifyItemTypes();
		return true;
	}

	/** Verifies a composite and every composite it is nested in, so an edit inside a nested composite reaches the outer ones. */
	void VerifyCompositeAndOuters(UEnvQueryGenerator_Composite& Composite)
	{
		UEnvQueryGenerator_Composite* Outermost = &Composite;
		while (UEnvQueryGenerator_Composite* Outer = Cast<UEnvQueryGenerator_Composite>(Outermost->GetOuter()))
		{
			Outermost = Outer;
		}
		VerifyCompositeItemTypesIfSupported(*Outermost);
	}
}

void UEnvQueryGenerator_Composite::PostLoad()
{
	Super::PostLoad();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		UE::AI::EQS::Private::VerifyCompositeItemTypesIfSupported(*this);
	}
}

void UEnvQueryGenerator_Composite::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	// Before Super: the base class refreshes EQS previews, which must see the verified item type.
	const FName PropertyName = PropertyChangedEvent.GetMemberPropertyName();
	if (PropertyName.IsNone()
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UEnvQueryGenerator_Composite, Generators)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UEnvQueryGenerator_Composite, bAllowDifferentItemTypes)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UEnvQueryGenerator_Composite, ForcedItemType))
	{
		UE::AI::EQS::Private::VerifyCompositeAndOuters(*this);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE

