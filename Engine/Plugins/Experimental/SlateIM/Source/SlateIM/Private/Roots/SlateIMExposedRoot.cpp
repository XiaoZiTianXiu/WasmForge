// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateIMExposedRoot.h"

#include "Misc/SlateIMSlotData.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SImWrapper.h"


FSlateIMExposedRoot::FSlateIMExposedRoot()
	: ExposedWidget(SNew(SImWrapper))
	, RootTab(SNew(SDockTab))
{
}

FSlateIMExposedRoot::~FSlateIMExposedRoot()
{
	ExposedWidget->SetContent(SNullWidget::NullWidget);
}

void FSlateIMExposedRoot::UpdateChild(TSharedRef<SWidget> Child, const FSlateIMSlotData& AlignmentData)
{
	ExposedWidget->SetContent(Child);
	ExposedWidget->SetPadding(AlignmentData.Padding);
	ExposedWidget->SetHAlign(AlignmentData.HorizontalAlignment);
	ExposedWidget->SetVAlign(AlignmentData.VerticalAlignment);
}

FSlateIMInputState& FSlateIMExposedRoot::GetInputState()
{
	return ExposedWidget->InputState;
}

TSharedRef<SDockTab> FSlateIMExposedRoot::GetRootTab() const
{
	return RootTab;
}

TSharedRef<SWidget> FSlateIMExposedRoot::GetExposedWidget() const
{
	return ExposedWidget;
}
