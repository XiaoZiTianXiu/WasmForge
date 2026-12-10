// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertySets/WeightMapSetProperties.h"
#include "WeightMapUtil.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WeightMapSetProperties)


void UWeightMapSetProperties::InitializeWeightMaps(const TArray<FName>& WeightMapNames)
{
	// populate weight maps list
	WeightMapsList.Add(TEXT("None"));
	for (FName Name : WeightMapNames)
	{
		WeightMapsList.Add(Name.ToString());
	}
	if (WeightMapNames.Contains(WeightMap) == false)		// discard restored value if it doesn't apply
	{
		WeightMap = FName(WeightMapsList[0]);
	}
}


void UWeightMapSetProperties::InitializeFromMesh(const FMeshDescription* Mesh)
{
	TArray<FName> TargetWeightMaps;
	UE::WeightMaps::FindVertexWeightMaps(Mesh, TargetWeightMaps);
	InitializeWeightMaps(TargetWeightMaps);
}

bool UWeightMapSetProperties::HasSelectedWeightMap() const
{
	return WeightMap != FName(WeightMapsList[0]);
}


TArray<FString> UWeightMapSetProperties::GetWeightMapsFunc()
{
	return WeightMapsList;
}

void UWeightMapSetProperties::SetSelectedFromWeightMapIndex(int32 Index)
{
	if (Index < 0)
	{
		WeightMap = FName(WeightMapsList[0]);
	}
	else
	{
		WeightMap = FName(WeightMapsList[Index+1]);
	}
}
