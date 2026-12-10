// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioInsightsTraceProviderBase.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Messages/SubmixTraceMessages.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "UObject/NameTypes.h"

#if WITH_EDITOR
#include "Delegates/Delegate.h"
#include "Providers/AssetProvider.h"
#endif // WITH_EDITOR

namespace UE::Audio::Insights
{
	class FSubmixTraceProvider : public TDeviceDataMapTraceProvider<uint32, TSharedPtr<FSubmixDashboardEntry>>, public TSharedFromThis<FSubmixTraceProvider>
	{
	public:
		FSubmixTraceProvider();
		virtual ~FSubmixTraceProvider();

		static FName GetName_Static();
		
		virtual UE::Trace::IAnalyzer* ConstructAnalyzer(TraceServices::IAnalysisSession& InSession) override;
		void RequestEntriesUpdate();

		// Latest values of the submixes InFilter matches on the device it selects. In the editor this includes every submix asset, loaded or not.
		TArray<FAudioInsightsSubmix> Find(const FAudioInsightsSubmixFilter& InFilter) const;

		// One series per matched submix and requested parameter (per channel for Envelope), read from the cache. Submixes are matched from the
		// loaded and alive messages around the window, so submixes unloaded within it are covered.
		TArray<FAudioInsightsHistorySeries> GetHistory(const FAudioInsightsSubmixFilter& InFilter, TConstArrayView<EAudioInsightsSubmixParameter> InParameters, const double InStartTime, const double InEndTime) const;

		DECLARE_DELEGATE_OneParam(FOnSubmixChanged, const uint32 /*SubmixId*/);
		FOnSubmixChanged OnSubmixAdded;
		FOnSubmixChanged OnSubmixRemoved;
		FOnSubmixChanged OnSubmixLoaded;

		DECLARE_DELEGATE(FOnSubmixListUpdated);
		FOnSubmixListUpdated OnSubmixListUpdated;

		DECLARE_DELEGATE(FOnTimeMarkerUpdated);
		FOnTimeMarkerUpdated OnTimeMarkerUpdated;

	protected:
		virtual void OnTraceChannelsEnabled() override;

	private:
		virtual bool ProcessMessages() override;

#if WITH_EDITOR
		virtual void OnTimeControlMethodReset() override;

		void HandleOnSubmixAssetAdded(const FString& InAssetPath);
		void HandleOnSubmixAssetRemoved(const FString& InAssetPath);
		void HandleOnSubmixAssetListUpdated(const TArray<FString>& InAssetPaths);
#endif // WITH_EDITOR

		virtual void OnTimingViewTimeMarkerChanged(double TimeMarker) override;

		FSubmixMessages TraceMessages;

#if WITH_EDITOR
		TAssetProvider<USoundSubmix> SubmixAssetProvider;
		bool bAssetsUpdated = false;
#endif // WITH_EDITOR
	};
} // namespace UE::Audio::Insights
