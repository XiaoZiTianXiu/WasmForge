// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "WebAPIEditorUtilities.h"

BEGIN_DEFINE_SPEC(FWebAPIEditorUtilitiesSpec,
	TEXT("Plugins.WebAPI.Editor.Utilities"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)

END_DEFINE_SPEC(FWebAPIEditorUtilitiesSpec)

void FWebAPIEditorUtilitiesSpec::Define()
{
	using namespace UE::WebAPI;
	
	Describe(TEXT("ToPascalCase"), [this]
	{
		It(TEXT("Strips leading illegal tokens"), [this]
		{
			const FStringView TestString = TEXT("$teststring");
			const FString ExpectedString = TEXT("teststring");

			const FString ResultString = UE::WebAPI::FWebAPIStringUtilities::Get()->MakeValidMemberName(TestString);

			// String equality is case-sensitive by default
			TestEqual("String doesn't contain illegal characters", ResultString, ExpectedString);
		});
	});
}

#endif
