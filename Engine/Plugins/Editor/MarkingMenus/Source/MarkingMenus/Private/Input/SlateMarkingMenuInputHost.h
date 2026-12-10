// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Input/Events.h"
#include "Input/MarkingMenuInputHost.h"
#include "InputCoreTypes.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "Widgets/MarkingMenuViewState.h"

class SWidget;
class SWindow;

namespace UE::MarkingMenus
{

/** True for the Slate widgets that take typed text, where a trigger key must type instead of opening a menu. */
bool IsEditableTextWidget(const SWidget& InWidget);

} // namespace UE::MarkingMenus

/** The input host used in the editor: reads input state from FSlateApplication and draws the menu in the window overlay. */
class FSlateMarkingMenuInputHost : public IMarkingMenuInputHost
{
public:
	//~ Begin IMarkingMenuInputHost
	virtual double GetCurrentTime() const override;
	virtual bool IsMarkingMenuEnabled() const override;
	virtual FMarkingMenuInputSettings GetInputSettings() const override;
	virtual const FMarkingMenuCustomization* FindMenuCustomization(FName InMenuName) const override;
	virtual const FMarkingMenuTriggerOverride* FindTriggerOverride(FName InTriggerName) const override;
	virtual bool IsCustomMenu(FName InMenuName) const override;
	virtual bool IsTextEntryFocused() const override;
	virtual bool IsModalOrMenuOpen() const override;
	virtual bool IsMouseBusy(const FKey& InIgnoredButton) const override;
	virtual bool IsApplicationActive() const override;
	virtual FVector2f GetCursorScreenPosition() const override;
	virtual FMarkingMenuInvocation MakeInvocation(const FVector2f& InScreenPosition) const override;
	virtual void ReplayKeyDown(const FKeyEvent& InKeyEvent) override;
	virtual void ShowMenuOverlay(const TSharedRef<SWindow>& InWindow, const TSharedRef<const FMarkingMenuViewState>& InViewState) override;
	virtual void HideMenuOverlay() override;
	//~ End IMarkingMenuInputHost

private:
	/** Weak so that an open menu never keeps a closed window alive. */
	TWeakPtr<SWindow> OverlayWindow;

	TSharedPtr<SWidget> OverlayWidget;
};
