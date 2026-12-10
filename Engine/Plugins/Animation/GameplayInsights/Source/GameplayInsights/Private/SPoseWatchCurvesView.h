// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SPropertiesDebugViewBase.h"

namespace TraceServices { class IAnalysisSession; }

class SPoseWatchCurvesView : public SPropertiesDebugViewBase
{
public:
	virtual void GetVariantsAtFrame(const TraceServices::FFrame& InFrame, TArray<TSharedRef<FVariantTreeNode>>& OutVariants) const override;
	virtual FName GetName() const override;
	
	void SetPoseWatchCurveFilter(uint64 InPoseWatchFilter, uint32 InCurveFilter)
	{
		PoseWatchFilter = InPoseWatchFilter;
		CurveFilter = InCurveFilter;
		bCurveFilterSet = true;
	}

	void ClearPoseWatchCurveFilter()
	{
		bCurveFilterSet = false;
	}

private:
	uint64 PoseWatchFilter = 0;
	uint32 CurveFilter = 0;
	bool bCurveFilterSet = false;
};