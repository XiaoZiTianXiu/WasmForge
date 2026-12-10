// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Facades/PVBudVectorsFacade.h"

#include "Facades/PVAttributesNames.h"

namespace PV::Facades
{
	FBudVectorsFacade::FBudVectorsFacade(FManagedArrayCollection& InCollection)
			: BudDirection(InCollection, AttributeNames::BudDirection, GroupNames::PointGroup)
	{}

	FBudVectorsFacade::FBudVectorsFacade(const FManagedArrayCollection& InCollection)
		: BudDirection(InCollection, AttributeNames::BudDirection, GroupNames::PointGroup)
	{}

	bool FBudVectorsFacade::IsValid() const
	{
		return BudDirection.IsValid();
	}

	const TArray<FVector3f>& FBudVectorsFacade::GetBudDirection(int32 Index) const
	{
		if(BudDirection.IsValid() && BudDirection.IsValidIndex(Index))
		{
			return BudDirection[Index];
		}

		static const TArray<FVector3f> EmptyBudDirections;
		return EmptyBudDirections;
	}

	TManagedArray<TArray<FVector3f>>& FBudVectorsFacade::ModifyBudDirections()
	{
		return BudDirection.Modify();
	}

	const TManagedArray<TArray<FVector3f>>& FBudVectorsFacade::GetBudDirections() const
	{
		return BudDirection.Get();
	}
}
