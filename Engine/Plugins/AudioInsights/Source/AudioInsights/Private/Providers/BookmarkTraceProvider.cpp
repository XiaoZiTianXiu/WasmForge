// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Providers/BookmarkTraceProvider.h"

#include "Cache/AudioInsightsCacheManager.h"
#include "IAudioInsightsModule.h"
#include "Messages/BookmarkTraceMessages.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Trace/Analyzer.h"
#include "TraceServices/Model/AnalysisSession.h"

namespace UE::Audio::Insights
{
	FBookmarkTraceProvider::FBookmarkTraceProvider()
		: FTraceProviderBase(GetName_Static())
	{
	}

	FBookmarkTraceProvider::~FBookmarkTraceProvider()
	{
	}

	FName FBookmarkTraceProvider::GetName_Static()
	{
		return "AudioInsightsBookmarkProvider";
	}

	TArray<FAudioInsightsBookmark> FBookmarkTraceProvider::FindBookmarks(const double InStartTime, const double InEndTime) const
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FBookmarkTraceProvider::FindBookmarks);

		const int32 PrefixLength = FCString::Strlen(AudioInsightsBookmarkPrefix);
		TArray<FAudioInsightsBookmark> Bookmarks;

		const FAudioInsightsCacheManager& CacheManager = IAudioInsightsModule::GetChecked().GetCacheManager();

		CacheManager.IterateOverRange<FBookmarkTraceMessage>(BookmarkMessageNames::Bookmark, InStartTime, InEndTime, [&Bookmarks, PrefixLength](const FBookmarkTraceMessage& InMessage)
		{
			Bookmarks.Add(FAudioInsightsBookmark{ .Time = InMessage.Timestamp, .Label = InMessage.Label.RightChop(PrefixLength) });
		});

		return Bookmarks;
	}

	UE::Trace::IAnalyzer* FBookmarkTraceProvider::ConstructAnalyzer(TraceServices::IAnalysisSession& InSession)
	{
		class FBookmarkTraceAnalyzer : public FTraceAnalyzerBase
		{
		public:
			FBookmarkTraceAnalyzer(TSharedRef<FBookmarkTraceProvider> InProvider)
				: FTraceAnalyzerBase(InProvider)
				, CacheManager(IAudioInsightsModule::GetChecked().GetCacheManager())
			{
			}

			virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override
			{
				FTraceAnalyzerBase::OnAnalysisBegin(Context);

				UE::Trace::IAnalyzer::FInterfaceBuilder& Builder = Context.InterfaceBuilder;
				Builder.RouteEvent(RouteId_Bookmark, "Misc", "Bookmark");
			}

			virtual bool OnHandleEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override
			{
				LLM_SCOPE_BYNAME(TEXT("Insights/FBookmarkTraceAnalyzer"));

				if (RouteId != RouteId_Bookmark)
				{
					return OnEventFailure(RouteId, Style, Context);
				}

				// Only cache bookmarks that originate from Audio Insights
				FBookmarkTraceMessage Message(Context);
				if (FStringView(Message.Label).StartsWith(AudioInsightsBookmarkPrefix, ESearchCase::CaseSensitive))
				{
					CacheManager.AddMessageToCache(MakeShared<FBookmarkTraceMessage>(MoveTemp(Message)));
				}

				return OnEventSuccess(RouteId, Style, Context);
			}

		private:
			enum : uint16
			{
				RouteId_Bookmark
			};

			// Captured on the game thread at analyzer construction; used to cache from the analysis thread
			FAudioInsightsCacheManager& CacheManager;
		};

		return new FBookmarkTraceAnalyzer(AsShared());
	}
} // namespace UE::Audio::Insights
