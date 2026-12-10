// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Views/SListView.h"

namespace TraceServices
{
	class IAnalysisSession;
}

namespace UE::IoStoreInsights
{
	namespace Private
	{ 
		struct FReadSizeHistogramItem
		{
			uint64 QuantizedReadSize = 0;
			uint32 Count = 0;
			float CountAsPct = 0;
			float CountAsPctNormalized = 0;
			double MinDuration = 0;
			double MaxDuration = 0;
		};
	}

	class SIoStoreAnalysisReadSizeHistogramView : public SListView<TSharedPtr<Private::FReadSizeHistogramItem>>
	{
		typedef SListView<TSharedPtr<Private::FReadSizeHistogramItem>> Super;

	public:
		SLATE_BEGIN_ARGS(SIoStoreAnalysisReadSizeHistogramView){}
			SLATE_ARGUMENT(TArray<TSharedPtr<Private::FReadSizeHistogramItem>>*, ListItemsSource)
		SLATE_END_ARGS()
		~SIoStoreAnalysisReadSizeHistogramView() = default;

		void Construct(const FArguments& InArgs);
		void SetAnalysisSession( const TraceServices::IAnalysisSession* InAnalysisSession );

	private:
		const TraceServices::IAnalysisSession* AnalysisSession = nullptr;

		TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<Private::FReadSizeHistogramItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
	};

} //namespace UE::IoStoreInsights

