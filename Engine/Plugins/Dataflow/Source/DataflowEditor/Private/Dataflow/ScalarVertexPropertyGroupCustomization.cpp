// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/ScalarVertexPropertyGroupCustomization.h"
#include "Dataflow/DataflowCollectionAddScalarVertexPropertyNode.h"

namespace UE::Dataflow
{
	TSharedRef<IPropertyTypeCustomization> FScalarVertexPropertyGroupCustomization::MakeInstance()
	{
		return MakeShareable(new FScalarVertexPropertyGroupCustomization);
	}

	TArray<FName> FScalarVertexPropertyGroupCustomization::GetTargetGroupNames(const FManagedArrayCollection& Collection) const
	{
		return FDataflowAddScalarVertexPropertyCallbackRegistry::Get().GetTargetGroupNames();
	}

	FName FScalarVertexPropertyGroupCustomization::GetCollectionPropertyName() const
	{
		return GET_MEMBER_NAME_CHECKED(FDataflowCollectionAddScalarVertexPropertyNode, Collection);
	}
}  // End namespace UE::Chaos::ClothAsset
