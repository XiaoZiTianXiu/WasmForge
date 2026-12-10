// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/ParallelFor.h"
#include "AudioCompressionSettingsUtils.h"
#include "Sound/SoundWave.h"

BEGIN_DEFINE_SPEC(
	FAudioCookOverridesSpec,
	TEXT("Audio.Editor.CookOverrides"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The platform-specific format name carries every override, as it's what the audio DDC key uses.
	static FString HashSuffix(const FPlatformAudioCookOverrides* Overrides)
	{
		return USoundWave::GetPlatformSpecificFormat(TEXT("BINKA"), Overrides).ToString();
	}

END_DEFINE_SPEC(FAudioCookOverridesSpec)

void FAudioCookOverridesSpec::Define()
{
	// Cooks and async loading read the overrides from many threads while the editor refreshes them. The races are too
	// narrow to fail here reliably; under TSAN this exercises the lock-free readers.
	It(TEXT("returns complete, unchanging overrides while other threads refresh them"), [this]()
	{
		const FString Expected = HashSuffix(FPlatformCompressionUtilities::GetCookOverrides());

		constexpr int32 NumCalls = 2000;
		TArray<FString> Suffixes;
		Suffixes.SetNum(NumCalls);
		ParallelFor(NumCalls, [&Suffixes](int32 Index)
		{
			const FPlatformAudioCookOverrides* Overrides = FPlatformCompressionUtilities::GetCookOverrides(nullptr, Index % 4 == 0);
			Suffixes[Index] = HashSuffix(Overrides);
		});

		int32 NumMismatches = 0;
		for (const FString& Suffix : Suffixes)
		{
			NumMismatches += (Suffix != Expected) ? 1 : 0;
		}
		TestEqual(TEXT("Calls that saw different overrides"), NumMismatches, 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
