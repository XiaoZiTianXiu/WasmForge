// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FloatingPropertiesLevelEditorWidgetContainer.h"
#include "SLevelViewport.h"
#include "Widgets/SFloatingPropertiesViewportWidget.h"

FFloatingPropertiesLevelEditorWidgetContainer::FFloatingPropertiesLevelEditorWidgetContainer(TSharedRef<SLevelViewport> InLevelViewport)
	: LevelViewportWeak(InLevelViewport)
{
}

FFloatingPropertiesLevelEditorWidgetContainer::~FFloatingPropertiesLevelEditorWidgetContainer()
{
	RemoveWidget();
}

bool FFloatingPropertiesLevelEditorWidgetContainer::SetWidget(TSharedRef<SFloatingPropertiesViewportWidget> InWidget)
{
	if (TSharedPtr<SLevelViewport> LevelViewport = LevelViewportWeak.Pin())
	{
		Widget = InWidget;
		LevelViewport->AddOverlayWidget(InWidget->AsWidget());
		return true;
	}

	return false;
}

TSharedPtr<SFloatingPropertiesViewportWidget> FFloatingPropertiesLevelEditorWidgetContainer::GetWidget() const
{
	return Widget;
}

bool FFloatingPropertiesLevelEditorWidgetContainer::RemoveWidget()
{
	if (TSharedPtr<SLevelViewport> LevelViewport = LevelViewportWeak.Pin())
	{
		if (Widget.IsValid())
		{
			LevelViewport->RemoveOverlayWidget(Widget->AsWidget());
			Widget.Reset();
			return true;
		}
	}

	return false;
}

bool FFloatingPropertiesLevelEditorWidgetContainer::IsValid() const
{
	return LevelViewportWeak.IsValid();
}

TSharedPtr<SLevelViewport> FFloatingPropertiesLevelEditorWidgetContainer::GetLevelViewport() const
{
	return LevelViewportWeak.Pin();
}
