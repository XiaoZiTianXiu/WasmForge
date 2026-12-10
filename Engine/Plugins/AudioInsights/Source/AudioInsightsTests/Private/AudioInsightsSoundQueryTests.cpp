// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "Queries/AudioInsightsSoundQueryUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Audio::Insights::SoundQueryTestsPrivate
{
	const FString ExplosionPath  = TEXT("/Game/Audio/SC_Explosion.SC_Explosion");
	const FString ExplosionName  = TEXT("SC_Explosion");
	const FString ExplosionActor = TEXT("BP_Grenade_C_1");
	const FString MusicPath      = TEXT("/Game/Audio/MS_Music.MS_Music");

	// Two wave instances (10 and 11) reporting across two render updates, each message with its own timestamp.
	const TArray<UE::Audio::Insights::Queries::FSoundWaveInstanceSample> TwoWaveInstanceSamples =
	{
		{ .Time = 1.0,    .WaveInstancePlayOrder = 10, .Value = 0.5f },
		{ .Time = 1.0001, .WaveInstancePlayOrder = 11, .Value = 0.8f },
		{ .Time = 1.02,   .WaveInstancePlayOrder = 10, .Value = 0.4f },
		{ .Time = 1.0201, .WaveInstancePlayOrder = 11, .Value = 0.6f },
	};
} // namespace UE::Audio::Insights::SoundQueryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioInsightsSoundQuerySpec, "Audio.Insights.Queries.Sounds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	void TestCombinedPoints(const TCHAR* InWhat, const EAudioInsightsSoundParameter InParameter, const float InFirstValue, const float InSecondValue);
END_DEFINE_SPEC(FAudioInsightsSoundQuerySpec)

void FAudioInsightsSoundQuerySpec::TestCombinedPoints(const TCHAR* InWhat, const EAudioInsightsSoundParameter InParameter, const float InFirstValue, const float InSecondValue)
{
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::SoundQueryTestsPrivate;

	const TArray<FAudioInsightsDataPoint> Points = CombineWaveInstanceSamples(InParameter, TwoWaveInstanceSamples);
	if (TestEqual(FString::Printf(TEXT("%s points"), InWhat), Points.Num(), 2))
	{
		TestEqual(FString::Printf(TEXT("%s first time"),   InWhat), Points[0].Time,  1.0);
		TestEqual(FString::Printf(TEXT("%s first value"),  InWhat), Points[0].Value, InFirstValue);
		TestEqual(FString::Printf(TEXT("%s second time"),  InWhat), Points[1].Time,  1.02);
		TestEqual(FString::Printf(TEXT("%s second value"), InWhat), Points[1].Value, InSecondValue);
	}
}

void FAudioInsightsSoundQuerySpec::Define()
{
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::SoundQueryTestsPrivate;

	Describe("MatchesSoundFilter", [this]()
	{
		constexpr EAudioInsightsSoundCategory Category = EAudioInsightsSoundCategory::SoundCue;
		constexpr int64 PlayOrderId = 42;

		It("matches everything with an empty filter", [this]()
		{
			TestTrue(TEXT("empty filter"), MatchesSoundFilter(FAudioInsightsSoundFilter(), ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));
		});

		It("matches actor labels exactly", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			
			Filter.ActorLabels = { TEXT("BP_Other_C_2"), ExplosionActor };
			TestTrue(TEXT("listed label"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));

			Filter.ActorLabels = { TEXT("BP_Grenade") };
			TestFalse(TEXT("partial label"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));
		});

		It("matches listed categories", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			
			Filter.Categories = { EAudioInsightsSoundCategory::MetaSound, EAudioInsightsSoundCategory::SoundCue };
			TestTrue(TEXT("listed category"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));

			Filter.Categories = { EAudioInsightsSoundCategory::MetaSound };
			TestFalse(TEXT("other category"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));
		});

		It("matches play order ids", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			
			Filter.PlayOrderIds = { 7, PlayOrderId };
			TestTrue(TEXT("listed id"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));

			Filter.PlayOrderIds = { 7 };
			TestFalse(TEXT("other id"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));
		});

		It("applies the shared asset path and name fields as well", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			
			Filter.ActorLabels = { ExplosionActor };
			Filter.NameContains = TEXT("music");
			TestFalse(TEXT("label matches, name does not"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));

			Filter.NameContains = TEXT("explosion");
			Filter.AssetPaths = { MusicPath };
			TestFalse(TEXT("name matches, path does not"), MatchesSoundFilter(Filter, ExplosionPath, ExplosionName, ExplosionActor, Category, PlayOrderId));
		});
	});

	Describe("CombineWaveInstanceSamples", [this]()
	{
		It("returns no points for no samples", [this]()
		{
			TestEqual(TEXT("points"), CombineWaveInstanceSamples(EAudioInsightsSoundParameter::Volume, TConstArrayView<FSoundWaveInstanceSample>()).Num(), 0);
		});

		It("passes the samples of a single wave instance through", [this]()
		{
			const TArray<FSoundWaveInstanceSample> Samples =
			{
				{ .Time = 1.0,  .WaveInstancePlayOrder = 10, .Value = 0.5f },
				{ .Time = 1.02, .WaveInstancePlayOrder = 10, .Value = 0.4f },
			};

			const TArray<FAudioInsightsDataPoint> Points = CombineWaveInstanceSamples(EAudioInsightsSoundParameter::Pitch, Samples);
			if (TestEqual(TEXT("points"), Points.Num(), 2))
			{
				TestEqual(TEXT("first value"),  Points[0].Value, 0.5f);
				TestEqual(TEXT("second value"), Points[1].Value, 0.4f);
			}
		});

		It("takes the max volume and priority per update, stamped with the update's first sample", [this]()
		{
			TestCombinedPoints(TEXT("volume"), EAudioInsightsSoundParameter::Volume, 0.8f, 0.6f);
			TestCombinedPoints(TEXT("priority"), EAudioInsightsSoundParameter::Priority, 0.8f, 0.6f);
		});

		It("takes the min distance and sums the render cost", [this]()
		{
			TestCombinedPoints(TEXT("distance"), EAudioInsightsSoundParameter::Distance, 0.5f, 0.4f);
			TestCombinedPoints(TEXT("render cost"), EAudioInsightsSoundParameter::RelativeRenderCost, 1.3f, 1.0f);
		});

		It("averages every other parameter", [this]()
		{
			TestCombinedPoints(TEXT("pitch"), EAudioInsightsSoundParameter::Pitch, 0.65f, 0.5f);
			TestCombinedPoints(TEXT("amplitude"), EAudioInsightsSoundParameter::Amplitude, 0.65f, 0.5f);
			TestCombinedPoints(TEXT("LPF"), EAudioInsightsSoundParameter::LPFFrequency, 0.65f, 0.5f);
		});
	});

	Describe("FSoundHistoryBuilder", [this]()
	{
		It("builds series for the sounds the filter matches, named like the dashboard", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			Filter.NameContains = TEXT("explosion");

			FSoundHistoryBuilder Builder(Filter, false /*bInTruncated*/);
			Builder.AddSound(1, ExplosionPath, ExplosionActor, EAudioInsightsSoundCategory::SoundCue);
			Builder.AddSound(2, MusicPath, FString(), EAudioInsightsSoundCategory::MetaSound);
			Builder.AddSample(EAudioInsightsSoundParameter::Volume, 1, 10, 1.0, 0.5f);
			Builder.AddSample(EAudioInsightsSoundParameter::Volume, 2, 20, 1.0, 1.0f);

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 1))
			{
				TestEqual(TEXT("id"), Series[0].Id, static_cast<int64>(1));
				TestEqual(TEXT("asset path"), Series[0].AssetPath, ExplosionPath);
				TestEqual(TEXT("display name"), Series[0].DisplayName, ExplosionName);
				TestEqual(TEXT("parameter"), Series[0].ParameterName, FName("Volume"));
				TestFalse(TEXT("truncated"), Series[0].bTruncated);
				TestEqual(TEXT("points"), Series[0].Points.Num(), 1);
			}
		});

		It("combines the wave instances of a sound and keeps parameters in sample order", [this]()
		{
			FSoundHistoryBuilder Builder(FAudioInsightsSoundFilter(), true /*bInTruncated*/);
			Builder.AddSound(1, ExplosionPath, ExplosionActor, EAudioInsightsSoundCategory::SoundCue);
			Builder.AddSample(EAudioInsightsSoundParameter::Pitch, 1, 10, 1.0, 1.0f);
			
			for (const FSoundWaveInstanceSample& Sample : TwoWaveInstanceSamples)
			{
				Builder.AddSample(EAudioInsightsSoundParameter::Volume, 1, Sample.WaveInstancePlayOrder, Sample.Time, Sample.Value);
			}

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 2))
			{
				TestEqual(TEXT("first parameter"), Series[0].ParameterName, FName("Pitch"));
				TestTrue(TEXT("first truncated"), Series[0].bTruncated);
				TestEqual(TEXT("second parameter"), Series[1].ParameterName, FName("Volume"));
				
				if (TestEqual(TEXT("volume points"), Series[1].Points.Num(), 2))
				{
					TestEqual(TEXT("first update max"), Series[1].Points[0].Value, 0.8f);
					TestEqual(TEXT("second update max"), Series[1].Points[1].Value, 0.6f);
				}
			}
		});

		It("ignores samples of unknown sounds, repeated additions and sounds without samples", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			Filter.ActorLabels = { ExplosionActor };

			FSoundHistoryBuilder Builder(Filter, false /*bInTruncated*/);
			Builder.AddSample(EAudioInsightsSoundParameter::Volume, 1, 10, 0.5, 0.5f);
			Builder.AddSound(1, ExplosionPath, ExplosionActor, EAudioInsightsSoundCategory::SoundCue);
			Builder.AddSound(1, ExplosionPath, TEXT("BP_Other_C_2"), EAudioInsightsSoundCategory::SoundCue);
			Builder.AddSound(3, ExplosionPath, ExplosionActor, EAudioInsightsSoundCategory::SoundCue);
			Builder.AddSample(EAudioInsightsSoundParameter::Volume, 1, 10, 1.0, 0.5f);

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 1))
			{
				TestEqual(TEXT("id"), Series[0].Id, static_cast<int64>(1));
				TestEqual(TEXT("points after the sound was added"), Series[0].Points.Num(), 1);
			}
		});

		It("keeps a rejected sound rejected when later calls would match", [this]()
		{
			FAudioInsightsSoundFilter Filter;
			Filter.ActorLabels = { ExplosionActor };

			FSoundHistoryBuilder Builder(Filter, false /*bInTruncated*/);
			Builder.AddSound(1, ExplosionPath, TEXT("BP_Other_C_2"), EAudioInsightsSoundCategory::SoundCue);
			Builder.AddSound(1, ExplosionPath, ExplosionActor, EAudioInsightsSoundCategory::SoundCue);
			
			Builder.AddSample(EAudioInsightsSoundParameter::Volume, 1, 10, 1.0, 0.5f);

			TestEqual(TEXT("series"), Builder.Build().Num(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
