// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioPropertiesParserNameMatch.h"

#include "AudioPropertiesParserBindings.generated.h"

class UAudioPropertiesBindings;
struct FAudioPropertiesSheet;

/*
*	UAudioPropertiesParserBindings
* 
*	Parses values from a Property Sheet to a target UObject 
*	following the name mappings defined in the BindingsAsset.
* 
*	Properties need to be of compatible types for values to be parsed.
* 
*/
UCLASS(MinimalAPI)
class UAudioPropertiesParserBindings : public UAudioPropertiesParserNameMatch
{
	GENERATED_BODY()

public:
	//The bindings that will be used to parse properties from the Sheet to the target asset
	UPROPERTY(EditAnywhere, Category = "AudioProperties")
	TObjectPtr<UAudioPropertiesBindings> BindingsAsset;

	virtual bool GenerateParsingData(TObjectPtr<const UObject> TargetObject, const FAudioPropertiesSheet& SourceSheet, UE::AudioGameplay::FAudioPropertiesParsingData& InOutData) const override;
	virtual bool ParseProperties(TObjectPtr<UObject> TargetObject, const FAudioPropertiesSheet& PropertiesToParse) const override;

protected:

#if WITH_EDITOR
	virtual bool GenerateParsingDataFromTargetClass(UClass* TargetClass, UE::AudioGameplay::FAudioPropertiesParsingData& InOutData) const override;
#endif
};