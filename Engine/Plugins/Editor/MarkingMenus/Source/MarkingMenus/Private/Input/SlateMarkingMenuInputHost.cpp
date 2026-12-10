// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/SlateMarkingMenuInputHost.h"

#include "Containers/Set.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "Layout/Visibility.h"
#include "Layout/WidgetPath.h"
#include "Logging/LogMacros.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenusLog.h"
#include "Math/UnrealMathUtility.h"
#include "Types/SlateEnums.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SMarkingMenu.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

static TAutoConsoleVariable<bool> CVarMarkingMenusEnabled(TEXT("MarkingMenus.Enabled"), true, TEXT("When false, marking menu triggers are ignored and keys behave normally."));

namespace UE::MarkingMenus
{

bool IsEditableTextWidget(const SWidget& InWidget)
{
	static const FName EditableTextType("SEditableText");
	static const FName MultiLineEditableTextType("SMultiLineEditableText");

	const FName WidgetType = InWidget.GetType();
	return WidgetType == EditableTextType || WidgetType == MultiLineEditableTextType;
}

} // namespace UE::MarkingMenus

double FSlateMarkingMenuInputHost::GetCurrentTime() const
{
	return FSlateApplication::Get().GetCurrentTime();
}

bool FSlateMarkingMenuInputHost::IsMarkingMenuEnabled() const
{
	return CVarMarkingMenusEnabled.GetValueOnGameThread();
}

FMarkingMenuInputSettings FSlateMarkingMenuInputHost::GetInputSettings() const
{
	const UMarkingMenuUserSettings* UserSettings = GetDefault<UMarkingMenuUserSettings>();

	FMarkingMenuInputSettings Settings;
	Settings.HoldDelaySeconds = UserSettings->HoldDelaySeconds;
	Settings.SelectionRadius = UserSettings->SelectionRadius;

	// A key-only menu leaves its tap-or-hold wait only through the dead zone, so one wider than the selection radius
	// would turn a quick flick that reached an entry into a tap.
	Settings.DeadZone = FMath::Min(UserSettings->DeadZone, UserSettings->SelectionRadius);
	return Settings;
}

const FMarkingMenuCustomization* FSlateMarkingMenuInputHost::FindMenuCustomization(FName InMenuName) const
{
	return GetDefault<UMarkingMenuUserSettings>()->FindMenuCustomization(InMenuName);
}

const FMarkingMenuTriggerOverride* FSlateMarkingMenuInputHost::FindTriggerOverride(FName InTriggerName) const
{
	return GetDefault<UMarkingMenuUserSettings>()->FindTriggerOverride(InTriggerName);
}

bool FSlateMarkingMenuInputHost::IsCustomMenu(FName InMenuName) const
{
	return GetDefault<UMarkingMenuUserSettings>()->FindCustomMenu(InMenuName) != nullptr;
}

bool FSlateMarkingMenuInputHost::IsTextEntryFocused() const
{
	const TSharedPtr<SWidget> FocusedWidget = FSlateApplication::Get().GetKeyboardFocusedWidget();
	return FocusedWidget.IsValid() && UE::MarkingMenus::IsEditableTextWidget(*FocusedWidget);
}

bool FSlateMarkingMenuInputHost::IsModalOrMenuOpen() const
{
	const FSlateApplication& SlateApp = FSlateApplication::Get();
	return SlateApp.GetActiveModalWindow().IsValid() || SlateApp.AnyMenusVisible();
}

bool FSlateMarkingMenuInputHost::IsMouseBusy(const FKey& InIgnoredButton) const
{
	const FSlateApplication& SlateApp = FSlateApplication::Get();
	if (SlateApp.HasAnyMouseCaptor())
	{
		return true;
	}

	for (const FKey& PressedButton : SlateApp.GetPressedMouseButtons())
	{
		if (PressedButton != InIgnoredButton)
		{
			return true;
		}
	}
	return false;
}

bool FSlateMarkingMenuInputHost::IsApplicationActive() const
{
	return FSlateApplication::Get().IsActive();
}

FVector2f FSlateMarkingMenuInputHost::GetCursorScreenPosition() const
{
	return FVector2f(FSlateApplication::Get().GetCursorPos());
}

FMarkingMenuInvocation FSlateMarkingMenuInputHost::MakeInvocation(const FVector2f& InScreenPosition) const
{
	FSlateApplication& SlateApp = FSlateApplication::Get();

	FMarkingMenuInvocation Invocation;
	Invocation.WidgetPath = SlateApp.LocateWindowUnderMouse(InScreenPosition, SlateApp.GetInteractiveTopLevelWindows());
	Invocation.ScreenPosition = InScreenPosition;

	// Selection must use the same units the overlay paints in, and SWindow paints at application scale times window DPI.
	float DPIScale = 0.0f;

	// GetWindow asserts on an empty path, which is what an empty spot of the desktop gives.
	if (Invocation.WidgetPath.IsValid())
	{
		const TSharedRef<SWindow> Window = Invocation.WidgetPath.GetWindow();
		Invocation.Window = Window;
		DPIScale = Window->GetDPIScaleFactor() * SlateApp.GetApplicationScale();
	}
	else
	{
		DPIScale = FPlatformApplicationMisc::GetDPIScaleFactorAtPoint(InScreenPosition.X, InScreenPosition.Y);
	}

	Invocation.DPIScale = DPIScale > 0.0f ? DPIScale : 1.0f;
	return Invocation;
}

void FSlateMarkingMenuInputHost::ReplayKeyDown(const FKeyEvent& InKeyEvent)
{
	FSlateApplication::Get().ProcessKeyDownEvent(InKeyEvent);
}

void FSlateMarkingMenuInputHost::ShowMenuOverlay(const TSharedRef<SWindow>& InWindow, const TSharedRef<const FMarkingMenuViewState>& InViewState)
{
	HideMenuOverlay();

	// On a window without an overlay, AddOverlaySlot ensures and adds the slot to a new overlay that is never painted.
	if (!InWindow->HasOverlay())
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Marking menu overlay not shown: window '%ls' has no overlay.", *InWindow->GetTitle().ToString());
		return;
	}

	const TSharedRef<SMarkingMenu> Widget = SNew(SMarkingMenu)
		.ViewState(InViewState)
		.Visibility(EVisibility::HitTestInvisible);

	// Filling the window gives the widget the window's own geometry, so a window-space position maps into it with AbsoluteToLocal.
	InWindow->AddOverlaySlot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			Widget
		];

	OverlayWindow = InWindow;
	OverlayWidget = Widget;
}

void FSlateMarkingMenuInputHost::HideMenuOverlay()
{
	// The processor also hides after the window has closed; that window's overlay is already gone, so only the references need clearing.
	const TSharedPtr<SWindow> Window = OverlayWindow.Pin();
	if (Window.IsValid() && OverlayWidget.IsValid())
	{
		Window->RemoveOverlaySlot(OverlayWidget.ToSharedRef());
	}

	OverlayWindow.Reset();
	OverlayWidget.Reset();
}
