// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class UToolMenu;
struct FToolMenuSection;
class FAssetSourceControlContextMenuState;

// Display source control options in the given menu section based on what's selected in the menu context
class FAssetSourceControlContextMenu
{
public:
	~FAssetSourceControlContextMenu();

	/** Makes the context menu widget */
	void MakeContextMenu(FToolMenuSection& InSection);

private:
	TSharedPtr<FAssetSourceControlContextMenuState> InnerState;
};
