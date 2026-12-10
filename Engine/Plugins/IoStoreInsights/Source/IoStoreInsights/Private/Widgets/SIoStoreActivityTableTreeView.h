// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InsightsCore/Table/Widgets/STableTreeView.h"
#include "ViewModels/IoStoreActivityTable.h"

namespace TraceServices { class IAnalysisSession; }

namespace UE::IoStoreInsights
{
	class SActivityTableTreeView : public UE::Insights::STableTreeView
	{
	public:
		virtual ~SActivityTableTreeView() = default;

		SLATE_BEGIN_ARGS(SActivityTableTreeView) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedPtr<FIoStoreActivityTable> InTablePtr);

		TSharedPtr<FIoStoreActivityTable> GetActivityTable() { return StaticCastSharedPtr<FIoStoreActivityTable>(GetTable()); }
		const TSharedPtr<FIoStoreActivityTable> GetActivityTable() const { return StaticCastSharedPtr<FIoStoreActivityTable>(GetTable()); }

		void SetRange(double InStartTime, double InEndTime);
		void SetAnalysisSession(const TraceServices::IAnalysisSession* InAnalysisSession);

		virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual void RebuildTree(bool bResync);

	private:
		bool bRangeDirty = false;
		double StartTime = 0.0;
		double EndTime = -1.0;
		const TraceServices::IAnalysisSession* AnalysisSession = nullptr;
	};

} //UE::IoStoreInsights
