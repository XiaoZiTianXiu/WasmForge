// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioDefines.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "Cache/IAudioCachedMessage.h"
#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Queries/AudioInsightsMixQueryUtils.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "Queries/AudioInsightsQueryUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Audio::Insights::MixQueryTestsPrivate
{
	const FString MusicSubmixPath    = TEXT("/Game/Audio/SM_Music.SM_Music");
	const FString MusicSubmixName    = TEXT("SM_Music");
	const FString SidechainBusPath   = TEXT("/Game/Audio/AB_Sidechain.AB_Sidechain");
	const FString SidechainBusName   = TEXT("AB_Sidechain");
	const FString CodeBusName        = TEXT("MusicSidechainBus");
	const FName EnvelopeName         = "Envelope";
	const FName HasActivityName      = "HasActivity";
	const FName TestMeterMessageName = "AudioInsightsMixQueryTestMeter";

	// Minimal cacheable meter message with the fields the history helpers read. The event-context constructor only satisfies TIsCacheableMessage and is never called.
	struct FTestMeterMessage : public IAudioCachedMessage
	{
		FTestMeterMessage(const double InTimestamp, const ::Audio::FDeviceId InDeviceId, const uint32 InId, const TArray<float>& InEnvelopeValues)
			: DeviceId(InDeviceId)
			, Id(InId)
			, EnvelopeValues(InEnvelopeValues)
		{
			Timestamp = InTimestamp;
		}

		FTestMeterMessage(const Trace::IAnalyzer::FOnEventContext& InContext)
		{
		}

		virtual uint32 GetSizeOf() const override { return sizeof(FTestMeterMessage); }
		virtual uint64 GetID() const override { return Id; }
		virtual const FName GetMessageName() const override { return TestMeterMessageName; }

		::Audio::FDeviceId DeviceId = INDEX_NONE;
		uint32 Id = INDEX_NONE;
		TArray<float> EnvelopeValues;
	};

	// Messages enter the cache through the core ticker, so flush it the way a frame would.
	void FlushCache()
	{
		FTSTicker::GetCoreTicker().Tick(0.0f);
	}

	// Two devices report the same id, as submixes and buses do, and a second id reports on the first device.
	void AddTwoDeviceMessages(FAudioInsightsCacheManager& OutCacheManager)
	{
		OutCacheManager.AddMessageToCache(MakeShared<FTestMeterMessage>(10.0, 1, 7, TArray<float>{ 0.1f, 0.2f }));
		OutCacheManager.AddMessageToCache(MakeShared<FTestMeterMessage>(10.0, 2, 7, TArray<float>{ 0.9f, 0.9f }));
		OutCacheManager.AddMessageToCache(MakeShared<FTestMeterMessage>(11.0, 1, 7, TArray<float>{ 0.3f, 0.4f }));
		OutCacheManager.AddMessageToCache(MakeShared<FTestMeterMessage>(11.0, 1, 8, TArray<float>{ 0.5f, 0.6f }));
		
		FlushCache();
	}
} // namespace UE::Audio::Insights::MixQueryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioInsightsSubmixQuerySpec, "Audio.Insights.Queries.Submixes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioInsightsSubmixQuerySpec)

void FAudioInsightsSubmixQuerySpec::Define()
{
	using namespace UE::Audio::Insights;
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::MixQueryTestsPrivate;

	Describe("MatchesSubmixFilter", [this]()
	{
		constexpr int64 SubmixId = 42;

		It("matches everything with an empty filter", [this]()
		{
			TestTrue(TEXT("empty filter"), MatchesSubmixFilter(FAudioInsightsSubmixFilter(), MusicSubmixPath, MusicSubmixName, SubmixId));
		});

		It("matches submix ids", [this]()
		{
			FAudioInsightsSubmixFilter Filter;
			Filter.SubmixIds = { 7, SubmixId };
			
			TestTrue(TEXT("listed id"), MatchesSubmixFilter(Filter, MusicSubmixPath, MusicSubmixName, SubmixId));

			Filter.SubmixIds = { 7 };
			
			TestFalse(TEXT("other id"), MatchesSubmixFilter(Filter, MusicSubmixPath, MusicSubmixName, SubmixId));
		});

		It("applies the shared asset path and name fields as well", [this]()
		{
			FAudioInsightsSubmixFilter Filter;
			Filter.SubmixIds = { SubmixId };
			Filter.NameContains = TEXT("reverb");
			
			TestFalse(TEXT("id matches, name does not"), MatchesSubmixFilter(Filter, MusicSubmixPath, MusicSubmixName, SubmixId));

			Filter.NameContains = TEXT("music");
			
			TestTrue(TEXT("id and name match"), MatchesSubmixFilter(Filter, MusicSubmixPath, MusicSubmixName, SubmixId));
		});
	});

	Describe("FMixHistoryBuilder", [this]()
	{
		It("splits channel values into one series per channel", [this]()
		{
			FMixHistoryBuilder Builder(false);
			Builder.AddEntry(1, MusicSubmixPath, MusicSubmixName);
			Builder.AddChannelValues(EnvelopeName, 1, 1.0, TArray<float>{ 0.1f, 0.2f });
			Builder.AddChannelValues(EnvelopeName, 1, 1.02, TArray<float>{ 0.3f, 0.4f });

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 2))
			{
				TestEqual(TEXT("id"),           Series[0].Id, static_cast<int64>(1));
				TestEqual(TEXT("asset path"),   Series[0].AssetPath, MusicSubmixPath);
				TestEqual(TEXT("display name"), Series[0].DisplayName, MusicSubmixName);
				TestEqual(TEXT("parameter"),    Series[0].ParameterName, EnvelopeName);
				TestFalse(TEXT("truncated"),    Series[0].bTruncated);

				TestEqual(TEXT("first channel"),  Series[0].Channel, 0);
				TestEqual(TEXT("second channel"), Series[1].Channel, 1);
				
				if (TestEqual(TEXT("second channel points"), Series[1].Points.Num(), 2))
				{
					TestEqual(TEXT("second channel first time"),   Series[1].Points[0].Time, 1.0);
					TestEqual(TEXT("second channel first value"),  Series[1].Points[0].Value, 0.2f);
					TestEqual(TEXT("second channel second time"),  Series[1].Points[1].Time, 1.02);
					TestEqual(TEXT("second channel second value"), Series[1].Points[1].Value, 0.4f);
				}
			}
		});

		It("starts a series for a channel that appears later", [this]()
		{
			FMixHistoryBuilder Builder(false);
			Builder.AddEntry(1, MusicSubmixPath, MusicSubmixName);
			Builder.AddChannelValues(EnvelopeName, 1, 1.0,  TArray<float>{ 0.1f });
			Builder.AddChannelValues(EnvelopeName, 1, 1.02, TArray<float>{ 0.2f, 0.3f });

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 2))
			{
				TestEqual(TEXT("first channel points"), Series[0].Points.Num(), 2);
				TestEqual(TEXT("later channel"), Series[1].Channel, 1);
				TestEqual(TEXT("later channel points"), Series[1].Points.Num(), 1);
			}
		});

		It("keeps scalar parameters off the channels and entries in the order they were added", [this]()
		{
			FMixHistoryBuilder Builder(true);
			Builder.AddEntry(2, SidechainBusPath, SidechainBusName);
			Builder.AddEntry(1, MusicSubmixPath, MusicSubmixName);
			Builder.AddValue(HasActivityName, 1, 1.0, 1.0f);
			Builder.AddValue(HasActivityName, 2, 1.0, 0.0f);

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 2))
			{
				TestEqual(TEXT("first added entry first"), Series[0].Id, static_cast<int64>(2));
				TestEqual(TEXT("no channel"), Series[0].Channel, static_cast<int32>(INDEX_NONE));
				TestEqual(TEXT("parameter"), Series[0].ParameterName, HasActivityName);
				TestTrue(TEXT("truncated"), Series[0].bTruncated);
				TestEqual(TEXT("second entry"), Series[1].Id, static_cast<int64>(1));
			}
		});

		It("drops values of entries that were not added and ignores repeated additions", [this]()
		{
			FMixHistoryBuilder Builder(false);
			Builder.AddValue(HasActivityName, 1, 0.5, 1.0f);
			Builder.AddEntry(1, MusicSubmixPath, MusicSubmixName);
			Builder.AddEntry(1, SidechainBusPath, SidechainBusName);
			Builder.AddEntry(3, SidechainBusPath, SidechainBusName);
			Builder.AddValue(HasActivityName, 1, 1.0, 1.0f);
			Builder.AddChannelValues(EnvelopeName, 4, 1.0, TArray<float>{ 0.1f });

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 1))
			{
				TestEqual(TEXT("first addition kept"), Series[0].AssetPath, MusicSubmixPath);
				TestEqual(TEXT("points after the entry was added"), Series[0].Points.Num(), 1);
			}
		});

		It("reports an id as new only the first time it is seen", [this]()
		{
			FMixHistoryBuilder Builder(false);
			
			TestTrue(TEXT("first sighting"), Builder.MarkSeen(1));
			TestFalse(TEXT("second sighting"), Builder.MarkSeen(1));
			TestTrue(TEXT("other id"), Builder.MarkSeen(2));
		});
	});

	Describe("AddDeviceHistoryEnvelopes", [this]()
	{
		It("reads the envelopes of the requested device per channel", [this]()
		{
			FAudioInsightsCacheManager CacheManager;
			
			AddTwoDeviceMessages(CacheManager);

			FMixHistoryBuilder Builder(false);
			Builder.AddEntry(7, MusicSubmixPath, MusicSubmixName);
			
			AddDeviceHistoryEnvelopes<FTestMeterMessage>(CacheManager, TestMeterMessageName, 1, EnvelopeName, 0.0, 100.0, Builder);

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 2))
			{
				if (TestEqual(TEXT("first channel points"), Series[0].Points.Num(), 2))
				{
					TestEqual(TEXT("first channel first value"),  Series[0].Points[0].Value, 0.1f);
					TestEqual(TEXT("first channel second value"), Series[0].Points[1].Value, 0.3f);
				}

				if (TestEqual(TEXT("second channel points"), Series[1].Points.Num(), 2))
				{
					TestEqual(TEXT("second channel first value"),  Series[1].Points[0].Value, 0.2f);
					TestEqual(TEXT("second channel second value"), Series[1].Points[1].Value, 0.4f);
				}
			}
		});
	});
}

BEGIN_DEFINE_SPEC(FAudioInsightsAudioBusQuerySpec, "Audio.Insights.Queries.AudioBuses", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioInsightsAudioBusQuerySpec)

void FAudioInsightsAudioBusQuerySpec::Define()
{
	using namespace UE::Audio::Insights;
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::MixQueryTestsPrivate;

	Describe("MatchesAudioBusFilter", [this]()
	{
		constexpr int64 AudioBusId = 42;

		It("matches everything with an empty filter", [this]()
		{
			TestTrue(TEXT("asset-based bus"), MatchesAudioBusFilter(FAudioInsightsAudioBusFilter(), SidechainBusPath, SidechainBusName, AudioBusId));
			TestTrue(TEXT("code-generated bus"), MatchesAudioBusFilter(FAudioInsightsAudioBusFilter(), FString(), CodeBusName, AudioBusId));
		});

		It("matches audio bus ids", [this]()
		{
			FAudioInsightsAudioBusFilter Filter;
			Filter.AudioBusIds = { 7, AudioBusId };
			
			TestTrue(TEXT("listed id"), MatchesAudioBusFilter(Filter, SidechainBusPath, SidechainBusName, AudioBusId));

			Filter.AudioBusIds = { 7 };
			
			TestFalse(TEXT("other id"), MatchesAudioBusFilter(Filter, SidechainBusPath, SidechainBusName, AudioBusId));
		});

		It("matches code-generated buses by name but never by asset path", [this]()
		{
			FAudioInsightsAudioBusFilter Filter;
			Filter.NameContains = TEXT("sidechain");
			
			TestTrue(TEXT("name"), MatchesAudioBusFilter(Filter, FString(), CodeBusName, AudioBusId));

			Filter.NameContains.Reset();
			Filter.AssetPaths = { SidechainBusPath };
			
			TestFalse(TEXT("asset path"), MatchesAudioBusFilter(Filter, FString(), CodeBusName, AudioBusId));
		});
	});

	Describe("AddDeviceHistoryValues", [this]()
	{
		It("reads the values of the requested device and window, keyed by message id", [this]()
		{
			FAudioInsightsCacheManager CacheManager;
			
			AddTwoDeviceMessages(CacheManager);

			FMixHistoryBuilder Builder(false);
			Builder.AddEntry(7, SidechainBusPath, SidechainBusName);
			Builder.AddEntry(8, FString(), CodeBusName);
			
			AddDeviceHistoryValues<FTestMeterMessage>(CacheManager, TestMeterMessageName, 1, HasActivityName, 10.5, 100.0, [](const FTestMeterMessage& InMessage) { return InMessage.EnvelopeValues[0]; }, Builder);

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 2))
			{
				TestEqual(TEXT("first id"), Series[0].Id, static_cast<int64>(7));
				if (TestEqual(TEXT("first id points in window"), Series[0].Points.Num(), 1))
				{
					TestEqual(TEXT("first id time"),  Series[0].Points[0].Time, 11.0);
					TestEqual(TEXT("first id value"), Series[0].Points[0].Value, 0.3f);
				}

				TestEqual(TEXT("second id"), Series[1].Id, static_cast<int64>(8));
				TestEqual(TEXT("second id points"), Series[1].Points.Num(), 1);
			}
		});

		It("skips devices other than the requested one", [this]()
		{
			FAudioInsightsCacheManager CacheManager;
			
			AddTwoDeviceMessages(CacheManager);

			FMixHistoryBuilder Builder(false);
			Builder.AddEntry(7, SidechainBusPath, SidechainBusName);
			
			AddDeviceHistoryValues<FTestMeterMessage>(CacheManager, TestMeterMessageName, 2, HasActivityName, 0.0, 100.0, [](const FTestMeterMessage& InMessage) { return InMessage.EnvelopeValues[0]; }, Builder);

			const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
			
			if (TestEqual(TEXT("series"), Series.Num(), 1) && TestEqual(TEXT("points"), Series[0].Points.Num(), 1))
			{
				TestEqual(TEXT("second device value"), Series[0].Points[0].Value, 0.9f);
			}
		});
	});

	Describe("AddDeviceHistoryParameters", [this]()
	{
		It("reads several parameters in one pass with the same series as one pass per parameter", [this]()
		{
			FAudioInsightsCacheManager CacheManager;
			
			AddTwoDeviceMessages(CacheManager);

			const TArray<TMessageParameter<FTestMeterMessage>> Parameters =
			{
				{ .ParameterName = HasActivityName, .GetValue = [](const FTestMeterMessage& InMessage) { return InMessage.EnvelopeValues[0]; } },
				{ .ParameterName = EnvelopeName,    .GetValue = [](const FTestMeterMessage& InMessage) { return InMessage.EnvelopeValues[1]; } },
			};

			FMixHistoryBuilder OnePassBuilder(false);
			OnePassBuilder.AddEntry(7, SidechainBusPath, SidechainBusName);
			OnePassBuilder.AddEntry(8, FString(), CodeBusName);
			
			AddDeviceHistoryParameters<FTestMeterMessage>(CacheManager, TestMeterMessageName, 1, Parameters, 0.0, 100.0, OnePassBuilder);

			FMixHistoryBuilder PerParameterBuilder(false);
			PerParameterBuilder.AddEntry(7, SidechainBusPath, SidechainBusName);
			PerParameterBuilder.AddEntry(8, FString(), CodeBusName);
			
			for (const TMessageParameter<FTestMeterMessage>& Parameter : Parameters)
			{
				AddDeviceHistoryValues<FTestMeterMessage>(CacheManager, TestMeterMessageName, 1, Parameter.ParameterName, 0.0, 100.0, Parameter.GetValue, PerParameterBuilder);
			}

			const TArray<FAudioInsightsHistorySeries> OnePass = OnePassBuilder.Build();
			
			const TArray<FAudioInsightsHistorySeries> PerParameter = PerParameterBuilder.Build();
			
			if (TestEqual(TEXT("series"), OnePass.Num(), 4) && TestEqual(TEXT("same series count"), PerParameter.Num(), OnePass.Num()))
			{
				for (int32 Index = 0; Index < OnePass.Num(); ++Index)
				{
					TestEqual(TEXT("id"), OnePass[Index].Id, PerParameter[Index].Id);
					TestEqual(TEXT("parameter"), OnePass[Index].ParameterName, PerParameter[Index].ParameterName);
					
					if (TestEqual(TEXT("points"), OnePass[Index].Points.Num(), PerParameter[Index].Points.Num()))
					{
						for (int32 PointIndex = 0; PointIndex < OnePass[Index].Points.Num(); ++PointIndex)
						{
							TestEqual(TEXT("time"),  OnePass[Index].Points[PointIndex].Time, PerParameter[Index].Points[PointIndex].Time);
							TestEqual(TEXT("value"), OnePass[Index].Points[PointIndex].Value, PerParameter[Index].Points[PointIndex].Value);
						}
					}
				}
			}
		});
	});
}

BEGIN_DEFINE_SPEC(FAudioInsightsOutputLoudnessQuerySpec, "Audio.Insights.Queries.OutputLoudness", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioInsightsOutputLoudnessQuerySpec)

void FAudioInsightsOutputLoudnessQuerySpec::Define()
{
	using namespace UE::Audio::Insights::Queries;

	It("names history series after the parameter enum values", [this]()
	{
		TestEqual(TEXT("true peak"), GetParameterName(EAudioInsightsOutputLoudnessParameter::TruePeak), FName("TruePeak"));
		TestEqual(TEXT("long-term loudness"), GetParameterName(EAudioInsightsOutputLoudnessParameter::LongTermLoudness), FName("LongTermLoudness"));
		TestEqual(TEXT("range upper bound"), GetParameterName(EAudioInsightsOutputLoudnessParameter::LoudnessRangeUpperBound), FName("LoudnessRangeUpperBound"));
	});

	It("builds unnamed series identified by the main submix id, parameters in the order of their first value", [this]()
	{
		constexpr int64 MainSubmixId = 1234;
		const FName TruePeakName = GetParameterName(EAudioInsightsOutputLoudnessParameter::TruePeak);
		const FName MomentaryName = GetParameterName(EAudioInsightsOutputLoudnessParameter::MomentaryLoudness);

		FMixHistoryBuilder Builder(false);
		Builder.AddEntry(MainSubmixId, FString(), FString());
		Builder.AddValue(MomentaryName, MainSubmixId, 1.0, -23.0f);
		Builder.AddValue(TruePeakName, MainSubmixId, 1.0, -1.5f);
		Builder.AddValue(MomentaryName, MainSubmixId, 1.1, -22.0f);

		const TArray<FAudioInsightsHistorySeries> Series = Builder.Build();
		if (TestEqual(TEXT("series"), Series.Num(), 2))
		{
			TestEqual(TEXT("id"), Series[0].Id, MainSubmixId);
			TestTrue(TEXT("no asset path"), Series[0].AssetPath.IsEmpty());
			TestTrue(TEXT("no display name"), Series[0].DisplayName.IsEmpty());
			TestEqual(TEXT("first parameter"), Series[0].ParameterName, MomentaryName);
			TestEqual(TEXT("first parameter points"), Series[0].Points.Num(), 2);
			TestEqual(TEXT("second parameter"), Series[1].ParameterName, TruePeakName);
			if (TestEqual(TEXT("second parameter points"), Series[1].Points.Num(), 1))
			{
				TestEqual(TEXT("true peak value"), Series[1].Points[0].Value, -1.5f);
			}
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
