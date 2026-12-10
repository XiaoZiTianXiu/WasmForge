// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioInsightsTraceProviderBase.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "Cache/IAudioCachedMessage.h"
#include "Containers/Ticker.h"
#include "Math/NumericLimits.h"
#include "Misc/AutomationTest.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "Queries/AudioInsightsQueryUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Audio::Insights::QueryTestsPrivate
{
	const FName TestValueMessageName = "AudioInsightsQueryTestValue";

	// Minimal cacheable message. The event-context constructor only satisfies TIsCacheableMessage and is never called.
	struct FTestValueMessage : public IAudioCachedMessage
	{
		FTestValueMessage(const double InTimestamp, const uint64 InId, const float InValue)
			: Id(InId)
			, Value(InValue)
		{
			Timestamp = InTimestamp;
		}

		FTestValueMessage(const Trace::IAnalyzer::FOnEventContext& InContext)
		{
		}

		virtual uint32 GetSizeOf() const override { return sizeof(FTestValueMessage); }
		virtual uint64 GetID() const override { return Id; }
		virtual const FName GetMessageName() const override { return TestValueMessageName; }

		uint64 Id   = 0;
		float Value = 0.0f;
	};

	// Exposes the protected device map so tests can seed per-device entries.
	class FTestDeviceProvider : public TDeviceDataMapTraceProvider<uint32, int32>
	{
	public:
		FTestDeviceProvider()
			: Super("AudioInsightsQueryTestProvider")
		{
		}

		virtual Trace::IAnalyzer* ConstructAnalyzer(TraceServices::IAnalysisSession& InSession) override { return nullptr; }

		void AddEntry(const ::Audio::FDeviceId InDeviceId, const uint32 InKey, const int32 InValue)
		{
			FindOrAddDeviceEntry(InDeviceId, InKey) = InValue;
		}
	};

	// Messages enter the cache through the core ticker, so flush it the way a frame would.
	void FlushCache()
	{
		FTSTicker::GetCoreTicker().Tick(0.0f);
	}
} // namespace UE::Audio::Insights::QueryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioInsightsQuerySpec, "Audio.Insights.Queries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAudioInsightsQuerySpec)

void FAudioInsightsQuerySpec::Define()
{
	using namespace UE::Audio::Insights;
	using namespace UE::Audio::Insights::Queries;
	using namespace UE::Audio::Insights::QueryTestsPrivate;

	Describe("MatchesFilter", [this]()
	{
		const FString AssetPath = TEXT("/Game/Audio/MS_Explosion.MS_Explosion");
		const FString DisplayName = TEXT("MS_Explosion");

		It("matches everything with an empty filter", [this, AssetPath, DisplayName]()
		{
			TestTrue(TEXT("empty filter"), MatchesFilter(FAudioInsightsQueryFilter(), AssetPath, DisplayName));
		});

		It("matches asset paths exactly", [this, AssetPath, DisplayName]()
		{
			FAudioInsightsQueryFilter Filter;
			Filter.AssetPaths = { TEXT("/Game/Audio/MS_Other.MS_Other"), AssetPath };
			
			TestTrue(TEXT("listed path"), MatchesFilter(Filter, AssetPath, DisplayName));

			Filter.AssetPaths = { TEXT("/Game/Audio/MS_Explosion") };
			
			TestFalse(TEXT("partial path"), MatchesFilter(Filter, AssetPath, DisplayName));
		});

		It("matches name substrings regardless of case", [this, AssetPath, DisplayName]()
		{
			FAudioInsightsQueryFilter Filter;
			Filter.NameContains = TEXT("explo");
			
			TestTrue(TEXT("substring"), MatchesFilter(Filter, AssetPath, DisplayName));

			Filter.NameContains = TEXT("music");
			
			TestFalse(TEXT("missing substring"), MatchesFilter(Filter, AssetPath, DisplayName));
		});

		It("requires both asset path and name to match", [this, AssetPath, DisplayName]()
		{
			FAudioInsightsQueryFilter Filter;
			Filter.AssetPaths = { AssetPath };
			Filter.NameContains = TEXT("music");
			
			TestFalse(TEXT("path matches, name does not"), MatchesFilter(Filter, AssetPath, DisplayName));
		});
	});

	Describe("device lookup", [this]()
	{
		It("finds explicit devices and returns null for devices without data", [this]()
		{
			FTestDeviceProvider Provider;
			Provider.AddEntry(1, 10, 100);
			Provider.AddEntry(2, 20, 200);

			const FTestDeviceProvider::FDeviceData* const FirstDevice = FindDeviceData(Provider, 1);
			
			if (TestNotNull(TEXT("device 1"), FirstDevice))
			{
				TestEqual(TEXT("device 1 entry"), FirstDevice->FindRef(10), 100);
			}

			TestNull(TEXT("device 3"), FindDeviceData(Provider, 3));
		});

		It("returns null for ids outside the device id range instead of wrapping", [this]()
		{
			FTestDeviceProvider Provider;
			Provider.AddEntry(1, 10, 100);

			// 2^32 + 1 narrows to device 1
			TestNull(TEXT("above uint32"), FindDeviceData(Provider, static_cast<int64>(MAX_uint32) + 2));
			TestNull(TEXT("negative"), FindDeviceData(Provider, -2));
		});

		It("resolves INDEX_NONE to the UI-filtered device", [this]()
		{
			const FTestDeviceProvider Provider;
			
			TestEqual(TEXT("filtered device"), ResolveDeviceId(Provider, INDEX_NONE), Provider.GetFilteredAudioDeviceID());
			TestEqual(TEXT("explicit device"), ResolveDeviceId(Provider, 7), static_cast<::Audio::FDeviceId>(7));
		});

		It("treats INDEX_NONE as known and rejects ids outside the device id range", [this]()
		{
			TestTrue(TEXT("INDEX_NONE"), IsKnownAudioDevice(INDEX_NONE));
			
			TestFalse(TEXT("negative"), IsKnownAudioDevice(-2));
			TestFalse(TEXT("above uint32"), IsKnownAudioDevice(static_cast<int64>(MAX_uint32) + 1));
		});

		It("accepts any id within the device id range for history", [this]()
		{
			TestTrue(TEXT("INDEX_NONE"), IsAudioDeviceIdInRange(INDEX_NONE));
			TestTrue(TEXT("zero"), IsAudioDeviceIdInRange(0));
			TestTrue(TEXT("max uint32"), IsAudioDeviceIdInRange(static_cast<int64>(MAX_uint32)));
			
			TestFalse(TEXT("negative"), IsAudioDeviceIdInRange(-2));
			TestFalse(TEXT("above uint32"), IsAudioDeviceIdInRange(static_cast<int64>(MAX_uint32) + 1));
		});
	});

	Describe("IsHistoryTruncated", [this]()
	{
		It("is false for an empty cache", [this]()
		{
			const FAudioInsightsCacheManager CacheManager;

			TestFalse(TEXT("truncated"), IsHistoryTruncated(CacheManager, 0.0));
		});

		It("flags windows that start before the oldest cached data", [this]()
		{
			FAudioInsightsCacheManager CacheManager;
			CacheManager.AddMessageToCache(MakeShared<FTestValueMessage>(10.0, 7, 0.1f));
			CacheManager.AddMessageToCache(MakeShared<FTestValueMessage>(11.0, 7, 0.2f));
			
			FlushCache();

			TestTrue(TEXT("starts before oldest"), IsHistoryTruncated(CacheManager, 5.0));
			
			TestFalse(TEXT("starts at oldest"), IsHistoryTruncated(CacheManager, 10.0));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
