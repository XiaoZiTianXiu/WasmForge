// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// TraceInsightsCore
#include "InsightsCore/Table/Widgets/STableTreeView.h"

namespace TraceServices
{
	class IAnalysisSession;
}

namespace UE::Insights
{

class FTable;

class SSessionTableTreeView : public STableTreeView
{
public:
	virtual ~SSessionTableTreeView() override;

protected:
	virtual void ConstructWidget(TSharedPtr<FTable> InTablePtr) override;

	/** Called when the analysis session has changed. */
	void InsightsManager_OnSessionChanged();

protected:
	/** The analysis session used to populate this widget. */
	TSharedPtr<const TraceServices::IAnalysisSession> Session;
};

} // namespace UE::Insights
