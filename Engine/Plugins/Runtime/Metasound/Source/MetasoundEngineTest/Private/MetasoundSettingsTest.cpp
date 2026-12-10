// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "MetasoundFrontendDocument.h"
#include "MetasoundSettings.h"
#include "Misc/Guid.h"
#include "UObject/Class.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaSoundSettingsGetPageNamesTest,
	TEXT("Audio.Metasound.MetaSoundSettings.GetPageNames"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetaSoundSettingsGetPageNamesTest::RunTest(const FString& Parameters)
{
	TArray<FName> Expected;
	GetDefault<UMetaSoundSettings>()->IteratePageSettings([&Expected](const FMetaSoundPageSettings& PageSettings)
	{
		Expected.Add(PageSettings.Name);
	});

	const TArray<FName> PageNames = UMetaSoundSettings::GetPageNames();
	UTEST_TRUE("Page names match page settings, in order", PageNames == Expected);
	UTEST_FALSE("Page names are not empty", PageNames.IsEmpty());
	UTEST_EQUAL("Default page is first", PageNames[0], FName(Metasound::Frontend::DefaultPageName));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaSoundSettingsGetQualityNamesTest,
	TEXT("Audio.Metasound.MetaSoundSettings.GetQualityNames"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetaSoundSettingsGetQualityNamesTest::RunTest(const FString& Parameters)
{
	TArray<FName> Expected;
	for (const FMetaSoundQualitySettings& Quality : GetDefault<UMetaSoundSettings>()->GetQualitySettings())
	{
		Expected.Add(Quality.Name);
	}

	UTEST_TRUE("Quality names match quality settings, in order", UMetaSoundSettings::GetQualityNames() == Expected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaSoundSettingsFindPageSettingsByIdTest,
	TEXT("Audio.Metasound.MetaSoundSettings.FindPageSettingsById"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetaSoundSettingsFindPageSettingsByIdTest::RunTest(const FString& Parameters)
{
	const UMetaSoundSettings* Settings = GetDefault<UMetaSoundSettings>();

	bool bAllFound = true;
	Settings->IteratePageSettings([this, Settings, &bAllFound](const FMetaSoundPageSettings& PageSettings)
	{
		const FMetaSoundPageSettings* Found = Settings->FindPageSettings(PageSettings.UniqueId);
		if (!Found || Found->Name != PageSettings.Name)
		{
			AddError(FString::Printf(TEXT("Page '%s' not found by its ID"), *PageSettings.Name.ToString()));
			bAllFound = false;
		}
	});
	UTEST_TRUE("Every configured page is found by its ID", bAllFound);

	UTEST_NULL("Unknown page ID is not found", Settings->FindPageSettings(FGuid::NewGuid()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaSoundSettingsGetPageNameUnknownIdTest,
	TEXT("Audio.Metasound.MetaSoundSettings.GetPageNameUnknownId"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetaSoundSettingsGetPageNameUnknownIdTest::RunTest(const FString& Parameters)
{
	// C++ callers rely on the default page fallback.
	UTEST_EQUAL("Unknown page ID gives the default page name",
		UMetaSoundSettings::GetPageName(FGuid::NewGuid()), FName(Metasound::Frontend::DefaultPageName));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaSoundSettingsPythonCallableTest,
	TEXT("Audio.Metasound.MetaSoundSettings.PythonCallable"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetaSoundSettingsPythonCallableTest::RunTest(const FString& Parameters)
{
	for (const FName FunctionName : { GET_FUNCTION_NAME_CHECKED(UMetaSoundSettings, GetPageNames), GET_FUNCTION_NAME_CHECKED(UMetaSoundSettings, GetQualityNames) })
	{
		const UFunction* Function = UMetaSoundSettings::StaticClass()->FindFunctionByName(FunctionName);
		UTEST_NOT_NULL(*FString::Printf(TEXT("%s is a UFUNCTION"), *FunctionName.ToString()), Function);
		UTEST_TRUE(*FString::Printf(TEXT("%s is PythonCallable"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
