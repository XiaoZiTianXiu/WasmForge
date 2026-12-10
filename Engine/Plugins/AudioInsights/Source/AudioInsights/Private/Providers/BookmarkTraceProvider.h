// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioInsightsTraceProviderBase.h"
#include "Containers/Array.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::Audio::Insights
{
	class FBookmarkTraceProvider
		: public FTraceProviderBase
		, public TSharedFromThis<FBookmarkTraceProvider>
	{
	public:
		FBookmarkTraceProvider();
		virtual ~FBookmarkTraceProvider();

		virtual UE::Trace::IAnalyzer* ConstructAnalyzer(TraceServices::IAnalysisSession& InSession) override;

		static FName GetName_Static();

		// Cached Audio Insights bookmarks with InStartTime <= Time <= InEndTime, oldest first. Labels come back without the Audio Insights prefix.
		TArray<FAudioInsightsBookmark> FindBookmarks(const double InStartTime, const double InEndTime) const;

	protected:
		virtual void OnTraceChannelsEnabled() override { /* Do Nothing */ }
	};
} // namespace UE::Audio::Insights
