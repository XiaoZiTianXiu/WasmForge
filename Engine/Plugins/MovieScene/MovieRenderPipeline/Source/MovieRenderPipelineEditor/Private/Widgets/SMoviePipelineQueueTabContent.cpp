// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SMoviePipelineQueueTabContent.h"
#include "SMoviePipelineQueuePanel.h"

// Analytics
#include "EngineAnalytics.h"
#include "Interfaces/IAnalyticsProvider.h"

#define LOCTEXT_NAMESPACE "SMoviePipelineQueueTabContent"

void SMoviePipelineQueueTabContent::Construct(const FArguments& InArgs)
{
	ChildSlot
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SAssignNew(WeakPanel, SMoviePipelineQueuePanel)
		];

	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("MoviePipeline.QueueTabOpened"));
	}
}



#undef LOCTEXT_NAMESPACE // SMoviePipelineQueueTabContent
