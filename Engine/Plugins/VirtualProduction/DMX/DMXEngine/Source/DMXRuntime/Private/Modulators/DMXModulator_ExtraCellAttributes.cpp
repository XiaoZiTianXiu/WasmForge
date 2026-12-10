// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modulators/DMXModulator_ExtraCellAttributes.h"


UDMXModulator_ExtraCellAttributes::UDMXModulator_ExtraCellAttributes()
{}

void UDMXModulator_ExtraCellAttributes::ModulateMatrix_Implementation(UDMXEntityFixturePatch* FixturePatch, const TArray<FDMXNormalizedAttributeValueMap>& InNormalizedMatrixAttributeValues, TArray<FDMXNormalizedAttributeValueMap>& OutNormalizedMatrixAttributeValues)
{
	OutNormalizedMatrixAttributeValues = InNormalizedMatrixAttributeValues;;

	for (FDMXNormalizedAttributeValueMap& NormalizedAttributeValueMap : OutNormalizedMatrixAttributeValues)
	{
		for (const TTuple<FDMXAttributeName, float>& ExtraAttributeNormalizedValuePair : ExtraAttributeNameToNormalizedValueMap)
		{
			NormalizedAttributeValueMap.Map.Add(ExtraAttributeNormalizedValuePair.Key, ExtraAttributeNormalizedValuePair.Value);
		}
	}
}
