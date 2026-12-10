// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SWidgetDrawer;
struct FWidgetDrawerConfig;

class SDisplayClusterOperatorStatusBar : public SCompoundWidget
{
public:
	static const FName StatusBarId;

public:
	SLATE_BEGIN_ARGS(SDisplayClusterOperatorStatusBar)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget Interface
	virtual bool SupportsKeyboardFocus() const override { return false; }
	//~ End SWidget Interface

	/** Registers a new drawer with this status bar. Registering will add a button to open and close the drawer */
	void RegisterDrawer(FWidgetDrawerConfig&& Drawer, int32 SlotIndex = INDEX_NONE);

	/** Gets whether a drawer with the specified ID is currently open */
	bool IsDrawerOpened(const FName DrawerId) const;

	/** Opens a drawer with the specified ID */
	void OpenDrawer(const FName DrawerId);

	/** Removes the drawer with the specified ID from the window at once, skipping its dismiss animation */
	void CloseDrawerImmediately(const FName DrawerId);

	/** Gets the IDs of the registered drawers, in registration order */
	const TArray<FName>& GetRegisteredDrawerIds() const { return RegisteredDrawerIds; }

	/**
	 * Dismisses an open drawer with an animation.  The drawer contents are removed once the animation is complete
	 *
	 * @param NewlyFocusedWidget Optional widget to focus
	 * @return true if any open drawer was dismissed
	 */
	bool DismissDrawer(const TSharedPtr<SWidget>& NewlyFocusedWidget);

private:
	TSharedPtr<SWidgetDrawer> WidgetDrawer;

	/** IDs of the drawers registered with WidgetDrawer, which doesn't expose them */
	TArray<FName> RegisteredDrawerIds;
};