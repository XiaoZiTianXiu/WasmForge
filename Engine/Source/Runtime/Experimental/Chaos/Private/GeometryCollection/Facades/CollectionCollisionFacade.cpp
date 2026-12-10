// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	GeometryCollection.cpp: FGeometryCollection methods.
=============================================================================*/

#include "GeometryCollection/Facades/CollectionCollisionFacade.h"
#include "GeometryCollection/GeometryCollection.h"

namespace GeometryCollection::Facades
{
	// Attributes
	const FName FCollisionFacade::IsCollisionEnabledAttributeName = "IsCollisionEnabled";

	FCollisionFacade::FCollisionFacade(FManagedArrayCollection& InCollection)
		: ConstCollection(InCollection)
		, Collection(&InCollection)
		, IsCollisionEnabledAttribute(InCollection, IsCollisionEnabledAttributeName, FGeometryCollection::VerticesGroup)
	{
		DefineSchema();
	}

	FCollisionFacade::FCollisionFacade(const FManagedArrayCollection& InCollection)
		: ConstCollection(InCollection)
		, Collection(nullptr)
		, IsCollisionEnabledAttribute(InCollection, IsCollisionEnabledAttributeName, FGeometryCollection::VerticesGroup)
	{
	}

	/** Define the facade */

	void FCollisionFacade::DefineSchema()
	{
		check(!IsConst());
		IsCollisionEnabledAttribute.AddAndFill(false);
	}

	bool FCollisionFacade::IsValid() const
	{
		return IsCollisionEnabledAttribute.IsValid();
	}

	void FCollisionFacade::SetCollisionEnabled(const TArray<int32>& VertexIndices)
	{
		check(!IsConst());
		TManagedArray<bool>& IsCollisionEnabledArray = IsCollisionEnabledAttribute.Modify();
		for (int32 VertexIdx : VertexIndices)
		{
			if (IsCollisionEnabledAttribute.IsValidIndex(VertexIdx))
			{
				IsCollisionEnabledArray[VertexIdx] = true;
			}
		}
	}

	bool FCollisionFacade::IsCollisionEnabled(int32 VertexIndex) const
	{
		if (IsCollisionEnabledAttribute.IsValid() && IsCollisionEnabledAttribute.IsValidIndex(VertexIndex))
		{
			return IsCollisionEnabledAttribute.Get()[VertexIndex];
		}
		return false;
	}
};


