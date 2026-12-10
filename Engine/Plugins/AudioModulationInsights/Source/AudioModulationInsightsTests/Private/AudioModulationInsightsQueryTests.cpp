// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioModulationInsightsQueryTypes.h"
#include "AudioModulationInsightsQueryUtils.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Queries/AudioInsightsQueryUtils.h"
#include "UObject/NameTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AudioModulationInsights::QueryTestsPrivate
{
	const FString MusicBusPath    = TEXT("/Game/Audio/CB_Music.CB_Music");
	const FString MusicBusName    = TEXT("CB_Music");
	const FString DuckingMixPath  = TEXT("/Game/Audio/CBM_Ducking.CBM_Ducking");
} // namespace AudioModulationInsights::QueryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioModulationInsightsModulatorQuerySpec, "Audio.ModulationInsights.Queries.Modulators", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioModulationInsightsModulatorQuerySpec)

void FAudioModulationInsightsModulatorQuerySpec::Define()
{
	using namespace AudioModulationInsights::Queries;
	using namespace AudioModulationInsights::QueryTestsPrivate;
	using namespace UE::Audio::Insights::Queries;

	Describe("MatchesModulatorFilter", [this]()
	{
		constexpr int64 ModulatorId = 42;
		constexpr EAudioModulationInsightsModulatorType ControlBus = EAudioModulationInsightsModulatorType::ControlBus;

		It("matches everything with an empty filter", [this]()
		{
			TestTrue(TEXT("empty filter"), MatchesModulatorFilter(FAudioModulationInsightsModulatorFilter(), MusicBusPath, MusicBusName, ModulatorId, ControlBus));
		});

		It("matches modulator types", [this]()
		{
			FAudioModulationInsightsModulatorFilter Filter;

			Filter.ModulatorTypes = { EAudioModulationInsightsModulatorType::Generator, ControlBus };

			TestTrue(TEXT("listed type"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));

			Filter.ModulatorTypes = { EAudioModulationInsightsModulatorType::ControlBusMix };

			TestFalse(TEXT("other type"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));
		});

		It("matches modulator ids", [this]()
		{
			FAudioModulationInsightsModulatorFilter Filter;

			Filter.ModulatorIds = { 7, ModulatorId };

			TestTrue(TEXT("listed id"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));

			Filter.ModulatorIds = { 7 };

			TestFalse(TEXT("other id"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));
		});

		It("applies the shared asset path and name fields as well", [this]()
		{
			FAudioModulationInsightsModulatorFilter Filter;

			Filter.ModulatorIds = { ModulatorId };
			Filter.AssetPaths   = { DuckingMixPath };

			TestFalse(TEXT("id matches, path does not"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));

			Filter.AssetPaths = { MusicBusPath };

			TestTrue(TEXT("id and path match"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));

			Filter.NameContains = TEXT("music");

			TestTrue(TEXT("name contains, any case"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));

			Filter.NameContains = TEXT("Ducking");

			TestFalse(TEXT("name does not contain"), MatchesModulatorFilter(Filter, MusicBusPath, MusicBusName, ModulatorId, ControlBus));
		});
	});

	It("names history series after the parameter enum values", [this]()
	{
		TestEqual(TEXT("value"), GetParameterName(EAudioModulationInsightsModulatorParameter::Value), FName("Value"));
		TestEqual(TEXT("is bypassed"), GetParameterName(EAudioModulationInsightsModulatorParameter::IsBypassed), FName("IsBypassed"));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
