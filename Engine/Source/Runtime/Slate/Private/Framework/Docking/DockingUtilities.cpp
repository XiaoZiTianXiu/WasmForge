// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DockingUtilities.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/SDockingTabStack.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Docking/SDockingArea.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"

namespace UE::Slate::Private
{

TSharedRef<SWindow> CreateFloatingWindowForTab(
	const TSharedRef<SDockTab>& InTab,
	const TSharedRef<FTabManager>& InTabManager,
	const TSharedPtr<SWindow>& InParentWindow,
	const FVector2D& InScreenPosition,
	const FVector2D& InClientSize)
{
	TSharedPtr<FTabManager> TabManagerToUse;
	if (InTab->GetTabRole() == ETabRole::NomadTab)
	{
		TabManagerToUse = FGlobalTabmanager::Get();
		InTab->SetTabManager(TabManagerToUse);
	}
	else
	{
		TabManagerToUse = InTabManager;
	}

	TSharedRef<SWindow> NewWindow = SNew(SWindow)
#if PLATFORM_MAC && ALPHA_BLENDED_WINDOWS
		// Needed for Slate-rendered Metal views in Xcode's view debugger and multi-view rendering.
		.SupportsTransparency(EWindowTransparency::PerPixel)
#endif
		.Title(FGlobalTabmanager::Get()->GetApplicationTitle())
		.AutoCenter(EAutoCenter::None)
		.ScreenPosition(InScreenPosition)
		.ClientSize(InClientSize)
		.CreateTitleBar(false);

	TSharedPtr<SDockingTabStack> NewDockNode;
	TSharedRef<SDockingArea> NewDockArea =
		SNew(SDockingArea, TabManagerToUse.ToSharedRef(), FTabManager::NewPrimaryArea())
		.ParentWindow(NewWindow)
		.InitialContent
		(
			SAssignNew(NewDockNode, SDockingTabStack, FTabManager::NewStack())
		);

	if (InTab->GetTabRole() == ETabRole::MajorTab || InTab->GetTabRole() == ETabRole::NomadTab)
	{
		TSharedPtr<SWindow> RootWindow = FGlobalTabmanager::Get()->GetRootWindow();
		if (RootWindow.IsValid())
		{
			// MajorTabs and NomadTabs are nested under the global root window.
			FSlateApplication::Get().AddWindowAsNativeChild(NewWindow, RootWindow.ToSharedRef())->SetContent(NewDockArea);
		}
		else
		{
			// No root window: app tabs get top-level windows and show up on the taskbar.
			FSlateApplication::Get().AddWindow(NewWindow)->SetContent(NewDockArea);
		}
	}
	else
	{
		// Other tab roles live in child windows: their lifetime is controlled by the top-level
		// window and they do not appear on the taskbar.
		if (InParentWindow.IsValid())
		{
			FSlateApplication::Get().AddWindowAsNativeChild(NewWindow, InParentWindow.ToSharedRef())->SetContent(NewDockArea);
		}
		else
		{
			FSlateApplication::Get().AddWindow(NewWindow)->SetContent(NewDockArea);
		}
	}

	// OpenTab after parenting so the window title is set correctly by the tab activation.
	NewDockNode->OpenTab(InTab);

	return NewWindow;
}

} // namespace UE::Slate::Private
