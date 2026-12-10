// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolkitBasedWidgetHost.h"

#include "Toolkits/IToolkitHost.h"

namespace UE::ControlRigEditor
{
FToolkitBasedWidgetHost::FToolkitBasedWidgetHost(const TSharedRef<IToolkitHost>& InToolkitHost)
	: ToolkitHost(InToolkitHost)
{
	ToolkitHost->OnActiveViewportChanged().AddRaw(this, &FToolkitBasedWidgetHost::OnActiveViewportChanged);
}

FToolkitBasedWidgetHost::~FToolkitBasedWidgetHost()
{
	ToolkitHost->OnActiveViewportChanged().RemoveAll(this);
}

void FToolkitBasedWidgetHost::AddWidgetToHost(const TSharedRef<SWidget>& Widget)
{
	ensure(!HostedWidget.IsValid());
	HostedWidget = Widget;
	ToolkitHost->AddViewportOverlayWidget(Widget);
}

void FToolkitBasedWidgetHost::RemoveWidgetFromHost()
{
	if (ensure(HostedWidget))
	{
		ToolkitHost->RemoveViewportOverlayWidget(HostedWidget.ToSharedRef());
	}
	HostedWidget.Reset();
}

void FToolkitBasedWidgetHost::OnActiveViewportChanged(TSharedPtr<IAssetViewport> OldViewport, TSharedPtr<IAssetViewport> NewViewport) const
{
	if (HostedWidget)
	{
		ToolkitHost->RemoveViewportOverlayWidget(HostedWidget.ToSharedRef(), OldViewport);
		ToolkitHost->AddViewportOverlayWidget(HostedWidget.ToSharedRef(), NewViewport);
	}
}
}
