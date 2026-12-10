// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GameplayAbilitySet.h"
#include "GameplayEffectComponents/AbilitiesGameplayEffectComponent.h"
#include "GameplayEffectComponents/CancelAbilityTagsGameplayEffectComponent.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR && WITH_METADATA

// PythonType meta exports these editor-facing types to Python without adding Blueprint exposure, so the properties that hold
// them convert through get_editor_property / set_editor_property.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameplayAbilitiesPythonExposureTest, "System.AbilitySystem.PythonExposure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGameplayAbilitiesPythonExposureTest::RunTest(const FString& Parameters)
{
	const UEnum* ComponentMode = StaticEnum<ECancelAbilityTagsGameplayEffectComponentMode>();
	TestTrue(TEXT("ECancelAbilityTagsGameplayEffectComponentMode is PythonType"), ComponentMode->HasMetaData(TEXT("PythonType")));
	TestFalse(TEXT("ECancelAbilityTagsGameplayEffectComponentMode is not BlueprintType"), ComponentMode->HasMetaData(TEXT("BlueprintType")));

	// GameplayEffectCreationData lives in the editor module, which this runtime module does not depend on.
	const UScriptStruct* CreationData = FindObject<UScriptStruct>(nullptr, TEXT("/Script/GameplayAbilitiesEditor.GameplayEffectCreationData"));
	TestNotNull(TEXT("GameplayEffectCreationData"), CreationData);

	const UScriptStruct* Structs[] = { FGameplayAbilitySpecConfig::StaticStruct(), FGameplayAbilityBindInfo::StaticStruct(), CreationData };
	for (const UScriptStruct* Struct : Structs)
	{
		if (Struct != nullptr)
		{
			TestTrue(FString::Printf(TEXT("%s is PythonType"), *Struct->GetName()), Struct->HasMetaData(TEXT("PythonType")));
			TestFalse(FString::Printf(TEXT("%s is not BlueprintType"), *Struct->GetName()), Struct->GetBoolMetaData(TEXT("BlueprintType")));
		}
	}
	return true;
}

#endif // WITH_EDITOR && WITH_METADATA
