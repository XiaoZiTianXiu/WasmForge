// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class SHorizontalBox;
class STextBlock;
class SVerticalBox;
struct FSimContentsView;

class SNPWindow;

class SNPSimFrameContents : public SCompoundWidget
{
public:

	SNPSimFrameContents();
	virtual ~SNPSimFrameContents();

	void Reset();

	SLATE_BEGIN_ARGS(SNPSimFrameContents) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<SNPWindow> InNPWindow);

	void NotifyContentClicked(const FSimContentsView& InView);

	TSharedPtr<SHorizontalBox> ContentsHBoxPtr;
	TSharedPtr<SVerticalBox> SystemFaultsVBoxPtr;

	TSharedPtr<STextBlock> SimInfoTextBlock;
	TSharedPtr<STextBlock> SimTickTextBlock;

	TSharedPtr<STextBlock> InputCmdTextBlock;
	TSharedPtr<STextBlock> SyncStateTextBlock;
	TSharedPtr<STextBlock> AuxStateTextBlock;

	TSharedPtr<SNPWindow> NPWindow;
};
