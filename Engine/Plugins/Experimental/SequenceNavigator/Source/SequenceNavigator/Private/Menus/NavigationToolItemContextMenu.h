// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationToolDefines.h"
#include "Templates/SharedPointer.h"

class FName;
class SWidget;
class UToolMenu;

namespace UE::SequenceNavigator
{

class FNavigationToolView;
class INavigationToolItem;

class FNavigationToolItemContextMenu : public TSharedFromThis<FNavigationToolItemContextMenu>
{
public:
	static FName GetMenuName();

	TSharedRef<SWidget> CreateMenu(const TSharedRef<FNavigationToolView>& InToolView
		, const TArray<FNavigationToolViewModelWeakPtr>& InWeakItemList);

protected:
	static void PopulateMenu(UToolMenu* const InMenu);

	static void CreateGenericSection(UToolMenu& InMenu);
	static void CreateToolSection(UToolMenu& InMenu);
	static void CreateMarkedFrameSection(UToolMenu& InMenu);
};

} // namespace UE::SequenceNavigator
