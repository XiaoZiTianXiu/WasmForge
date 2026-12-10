// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Queries/AudioInsightsEventQueryUtils.h"
#include "Queries/AudioInsightsQueryTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Audio::Insights::EventQueryTestsPrivate
{
	const FString ExplosionPath  = TEXT("/Game/Audio/SC_Explosion.SC_Explosion");
	const FString ExplosionName  = TEXT("SC_Explosion");
	const FString ExplosionActor = TEXT("BP_Grenade_C_1");
	const FString PlayingEvent   = TEXT("Playing");
} // namespace UE::Audio::Insights::EventQueryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioInsightsAudioEventQuerySpec, "Audio.Insights.Queries.AudioEvents", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioInsightsAudioEventQuerySpec)

void FAudioInsightsAudioEventQuerySpec::Define()
{
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::EventQueryTestsPrivate;

	Describe("MatchesAudioEventFilter", [this]()
	{
		constexpr int64 PlayOrderId = 42;

		It("matches everything with an empty filter", [this]()
		{
			TestTrue(TEXT("sound event"), MatchesAudioEventFilter(FAudioInsightsAudioEventFilter(), PlayingEvent, ExplosionPath, ExplosionName, ExplosionActor, PlayOrderId));
			TestTrue(TEXT("event without a sound"), MatchesAudioEventFilter(FAudioInsightsAudioEventFilter(), TEXT("Custom"), FString(), FString(), FString(), INDEX_NONE));
		});

		It("matches event names exactly", [this]()
		{
			FAudioInsightsAudioEventFilter Filter;
			Filter.EventNames = { TEXT("Stopped"), PlayingEvent };
			
			TestTrue(TEXT("listed name"), MatchesAudioEventFilter(Filter, PlayingEvent, ExplosionPath, ExplosionName, ExplosionActor, PlayOrderId));

			Filter.EventNames = { TEXT("Play") };
			
			TestFalse(TEXT("partial name"), MatchesAudioEventFilter(Filter, PlayingEvent, ExplosionPath, ExplosionName, ExplosionActor, PlayOrderId));
		});

		It("matches actor labels and play order ids exactly", [this]()
		{
			FAudioInsightsAudioEventFilter Filter;
			Filter.ActorLabels = { ExplosionActor };
			Filter.PlayOrderIds = { PlayOrderId };
			
			TestTrue(TEXT("label and id"), MatchesAudioEventFilter(Filter, PlayingEvent, ExplosionPath, ExplosionName, ExplosionActor, PlayOrderId));
			
			TestFalse(TEXT("other id"), MatchesAudioEventFilter(Filter, PlayingEvent, ExplosionPath, ExplosionName, ExplosionActor, 7));
			TestFalse(TEXT("other label"), MatchesAudioEventFilter(Filter, PlayingEvent, ExplosionPath, ExplosionName, TEXT("BP_Grenade_C_2"), PlayOrderId));
		});

		It("applies the shared asset path and name fields as well", [this]()
		{
			FAudioInsightsAudioEventFilter Filter;
			Filter.EventNames = { PlayingEvent };
			Filter.NameContains = TEXT("explo");
			
			TestTrue(TEXT("name and event match"), MatchesAudioEventFilter(Filter, PlayingEvent, ExplosionPath, ExplosionName, ExplosionActor, PlayOrderId));

			Filter.NameContains.Reset();
			Filter.AssetPaths = { ExplosionPath };
			
			TestFalse(TEXT("event without an asset"), MatchesAudioEventFilter(Filter, PlayingEvent, FString(), FString(), FString(), INDEX_NONE));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
