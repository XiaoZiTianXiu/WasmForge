// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FLiveSessionTracker;

namespace UE::EditorTraceUtilities
{
struct FTraceFileInfo;

/**
 *  A widget that shows an entry in the recent traces submenu.
 */
class SRecentTracesListEntry : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SRecentTracesListEntry) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<FTraceFileInfo> InTrace, const FString& InStorePath, TSharedPtr<FLiveSessionTracker> InLiveSessionTracker);

private:
	FReply OpenContainingFolder();

	EVisibility GetLiveLabelVisibility() const;

private:
	FString StorePath;
	TSharedPtr<FTraceFileInfo> TraceInfo;
	FString TraceName;
	TSharedPtr<FLiveSessionTracker> LiveSessionTracker;
};
}

