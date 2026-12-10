// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDefines.h"
#include "Sound/SoundWave.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FSoundWaveDurationSpec,
	TEXT("Audio.Editor.SoundWaveDuration"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr float SourceLength = 120.0f;

	USoundWave* NewWave(bool bLooping)
	{
		USoundWave* Wave = NewObject<USoundWave>();
		Wave->Duration = SourceLength;
		Wave->bLooping = bLooping;
		return Wave;
	}

END_DEFINE_SPEC(FSoundWaveDurationSpec)

void FSoundWaveDurationSpec::Define()
{
	It(TEXT("reports a looping wave as indefinite but keeps its length in Duration"), [this]()
	{
		const USoundWave* Wave = NewWave(true);
		TestEqual(TEXT("GetDuration"), Wave->GetDuration(), INDEFINITELY_LOOPING_DURATION);
		TestEqual(TEXT("Duration"), Wave->Duration, SourceLength);
	});

	It(TEXT("reports a one-shot wave's length from both"), [this]()
	{
		const USoundWave* Wave = NewWave(false);
		TestEqual(TEXT("GetDuration"), Wave->GetDuration(), SourceLength);
		TestEqual(TEXT("Duration"), Wave->Duration, SourceLength);
	});

	// Scripts read the length through this property, since GetDuration isn't exposed to them.
	It(TEXT("exposes Duration to scripts"), [this]()
	{
		const FProperty* DurationProperty = FindFProperty<FProperty>(USoundBase::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundBase, Duration));
		if (TestNotNull(TEXT("Duration property"), DurationProperty))
		{
			TestTrue(TEXT("Blueprint visible"), DurationProperty->HasAnyPropertyFlags(CPF_BlueprintVisible));
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
