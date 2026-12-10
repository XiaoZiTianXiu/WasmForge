// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "Queries/AudioInsightsQueryUtils.h"
#include "Queries/AudioInsightsVirtualLoopQueryUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Audio::Insights::VirtualLoopQueryTestsPrivate
{
	const FString AmbiencePath  = TEXT("/Game/Audio/MS_WindLoop.MS_WindLoop");
	const FString AmbienceName  = TEXT("MS_WindLoop");
	const FString ExplosionPath = TEXT("/Game/Audio/SC_Explosion.SC_Explosion");
} // namespace UE::Audio::Insights::VirtualLoopQueryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioInsightsVirtualLoopQuerySpec, "Audio.Insights.Queries.VirtualLoops", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioInsightsVirtualLoopQuerySpec)

void FAudioInsightsVirtualLoopQuerySpec::Define()
{
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::VirtualLoopQueryTestsPrivate;

	Describe("MatchesVirtualLoopFilter", [this]()
	{
		constexpr int64 PlayOrderId = 42;

		It("matches everything with an empty filter", [this]()
		{
			TestTrue(TEXT("empty filter"), MatchesVirtualLoopFilter(FAudioInsightsVirtualLoopFilter(), AmbiencePath, AmbienceName, PlayOrderId));
		});

		It("matches play order ids", [this]()
		{
			FAudioInsightsVirtualLoopFilter Filter;
			Filter.PlayOrderIds = { 7, PlayOrderId };
			
			TestTrue(TEXT("listed id"), MatchesVirtualLoopFilter(Filter, AmbiencePath, AmbienceName, PlayOrderId));

			Filter.PlayOrderIds = { 7 };
			
			TestFalse(TEXT("other id"), MatchesVirtualLoopFilter(Filter, AmbiencePath, AmbienceName, PlayOrderId));
		});

		It("applies the shared asset path and name fields as well", [this]()
		{
			FAudioInsightsVirtualLoopFilter Filter;
			Filter.PlayOrderIds = { PlayOrderId };
			Filter.AssetPaths = { ExplosionPath };
			
			TestFalse(TEXT("id matches, path does not"), MatchesVirtualLoopFilter(Filter, AmbiencePath, AmbienceName, PlayOrderId));

			Filter.AssetPaths = { AmbiencePath };
			
			TestTrue(TEXT("id and path match"), MatchesVirtualLoopFilter(Filter, AmbiencePath, AmbienceName, PlayOrderId));
		});
	});

	It("names history series after the parameter enum values", [this]()
	{
		TestEqual(TEXT("time virtualized"), GetParameterName(EAudioInsightsVirtualLoopParameter::TimeVirtualized), FName("TimeVirtualized"));
		TestEqual(TEXT("playback time"), GetParameterName(EAudioInsightsVirtualLoopParameter::PlaybackTime), FName("PlaybackTime"));
		TestEqual(TEXT("update interval"), GetParameterName(EAudioInsightsVirtualLoopParameter::UpdateInterval), FName("UpdateInterval"));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
