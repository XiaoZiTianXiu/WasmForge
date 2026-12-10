// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDisplayClusterOperatorStatusBar.h"

#include "Framework/Application/SlateApplication.h"
#include "SWidgetDrawer.h"
#include "Widgets/Layout/SBox.h"

const FName SDisplayClusterOperatorStatusBar::StatusBarId = FName("DisplayClusterOperatorStatusBar");

void SDisplayClusterOperatorStatusBar::Construct(const FArguments& InArgs)
{
    ChildSlot
	[
		SNew(SBox)
		.HeightOverride(FAppStyle::Get().GetFloat("StatusBar.Height"))
		[
			SAssignNew(WidgetDrawer, SWidgetDrawer, StatusBarId)
		]
	];
}

void SDisplayClusterOperatorStatusBar::RegisterDrawer(FWidgetDrawerConfig&& Drawer, int32 SlotIndex)
{
	RegisteredDrawerIds.AddUnique(Drawer.UniqueId);
	WidgetDrawer->RegisterDrawer(MoveTemp(Drawer), SlotIndex);
}

bool SDisplayClusterOperatorStatusBar::IsDrawerOpened(const FName DrawerId) const
{
	return WidgetDrawer->IsDrawerOpened(DrawerId);
}

void SDisplayClusterOperatorStatusBar::OpenDrawer(const FName DrawerId)
{
	WidgetDrawer->OpenDrawer(DrawerId);
}

void SDisplayClusterOperatorStatusBar::CloseDrawerImmediately(const FName DrawerId)
{
	WidgetDrawer->CloseDrawerImmediately(DrawerId);
}

bool SDisplayClusterOperatorStatusBar::DismissDrawer(const TSharedPtr<SWidget>& NewlyFocusedWidget)
{
	return WidgetDrawer->DismissDrawer(NewlyFocusedWidget);
}