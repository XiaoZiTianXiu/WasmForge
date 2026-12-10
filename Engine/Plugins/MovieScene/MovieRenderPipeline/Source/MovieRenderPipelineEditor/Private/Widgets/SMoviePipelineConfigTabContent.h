// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class UMoviePipelineConfigBase;
class SMoviePipelineConfigPanel;

class SMoviePipelineConfigTabContent : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SMoviePipelineConfigTabContent){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Set this tab up for a specific Pipeline preset. Passing nullptr will initialize a default pipeline. */
	void SetupForPipeline(UMoviePipelineConfigBase* BasePreset);

private:
	EActiveTimerReturnType OnActiveTimer(double InCurrentTime, float InDeltaTime);

private:
	TWeakPtr<SMoviePipelineConfigPanel> WeakPanel;
};
