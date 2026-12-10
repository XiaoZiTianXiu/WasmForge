// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FExtender;
struct FInsightsMajorTabConfig;

namespace UE::Insights::NetworkingProfiler
{

class SNetworkingProfilerWindow;

class SNetworkingProfilerToolbar : public SCompoundWidget
{
public:
	/** Default constructor. */
	SNetworkingProfilerToolbar();

	/** Virtual destructor. */
	virtual ~SNetworkingProfilerToolbar();

	SLATE_BEGIN_ARGS(SNetworkingProfilerToolbar) {}
	SLATE_ARGUMENT(TSharedPtr<FExtender>, ToolbarExtender);
	SLATE_END_ARGS()

	/**
	 * Construct this widget
	 *
	 * @param InArgs The declaration data for this widget
	 */
	void Construct(const FArguments& InArgs, TSharedRef<SNetworkingProfilerWindow> InProfilerWindow, const FInsightsMajorTabConfig& Config);
};

} // namespace UE::Insights::NetworkingProfiler
