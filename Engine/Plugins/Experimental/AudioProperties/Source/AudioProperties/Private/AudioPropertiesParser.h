// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UObject; 
class UAudioPropertiesSheetAsset;
struct FAudioPropertiesSheet;

namespace UE
{
	namespace AudioGameplay
	{
		struct FAudioPropertiesParsingData;
	}
}

class FAudioPropertiesParser
{
public:
	static void GenerateNameMatchedParsingData(UE::AudioGameplay::FAudioPropertiesParsingData& ParsingData);
	static void InjectPropertyValuesIntoObject(UObject& TargetObject, const UE::AudioGameplay::FAudioPropertiesParsingData& ParsingData);
	
#if WITH_EDITOR
	static bool ShouldApplyTargetMetadataToProperties(const UE::AudioGameplay::FAudioPropertiesParsingData& ParsingData);
	static void ApplyTargetMetadataToSheetTree(UAudioPropertiesSheetAsset& InSheetAsset, const UE::AudioGameplay::FAudioPropertiesParsingData& ParsingData);
#endif
};