// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Sound/AudioSettings.h"
#include "Sound/SoundWave.h"
#include "SoundCueContainer.h"
#include "SoundCueTemplateSettings.h"
#include "UObject/Package.h"

BEGIN_DEFINE_SPEC(
	FSoundCueTemplateSettingsSpec,
	TEXT("Audio.Editor.SoundCueTemplateSettings"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FSoundCueTemplateSettingsSpec)

void FSoundCueTemplateSettingsSpec::Define()
{
	It(TEXT("has a quality level for each Audio Settings quality level"), [this]()
	{
		TestEqual(TEXT("Quality levels"), GetDefault<USoundCueTemplateSettings>()->GetQualityLevelSettingsNum(), GetDefault<UAudioSettings>()->GetQualityLevelSettingsNum());
	});

	It(TEXT("lets a Container build its graph"), [this]()
	{
		USoundCueContainer* Container = NewObject<USoundCueContainer>(GetTransientPackage());
		Container->Variations.Add(NewObject<USoundWave>(GetTransientPackage()));
		Container->RebuildGraph(*Container);
		TestNotNull(TEXT("Graph root"), Container->FirstNode.Get());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
