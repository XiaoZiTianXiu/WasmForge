// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

struct FToolMenuSection;
class FFileSourceControlContextMenuState;
class UContentBrowserDataMenuContext_FileMenu;
class UContentBrowserDataMenuContext_FolderMenu;

// Display source control options in the given menu section based on what's selected in the menu context
class FFileSourceControlContextMenu
{
public:
	~FFileSourceControlContextMenu();

	/** Makes the context menu widget */
	void MakeContextMenu(FToolMenuSection& InSection, const UContentBrowserDataMenuContext_FileMenu* InFileMenuContext, const UContentBrowserDataMenuContext_FolderMenu* InFolderMenuContext);

private:
	TSharedPtr<FFileSourceControlContextMenuState> InnerState;
};
