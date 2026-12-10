// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/SelectionGroupCustomization.h"
#include "ChaosClothAsset/CollectionClothFacade.h"

namespace UE::Chaos::ClothAsset
{
	TSharedRef<IPropertyTypeCustomization> FSelectionGroupCustomization::MakeInstance()
	{
		return MakeShareable(new FSelectionGroupCustomization);
	}

	TArray<FName> FSelectionGroupCustomization::GetTargetGroupNames(const FManagedArrayCollection& /*Collection*/) const
	{
		return FCollectionClothFacade::GetValidClothCollectionGroupName();
	}
}  // End namespace UE::Chaos::ClothAsset
