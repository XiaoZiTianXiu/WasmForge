// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once


#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "SLevelEditor.h"

/**
 * Level editor menu
 */
class FLevelEditorMenu
{

public:

	static void RegisterLevelEditorMenus();

	/**
	 * Static: Creates a widget for the level editor's menu
	 *
	 * @return	New widget
	 */
	static TSharedRef< SWidget > MakeLevelEditorMenu( const TSharedPtr<FUICommandList>& CommandList, TSharedPtr<class SLevelEditor> LevelEditor );
private:
	static void RegisterBuildMenu();
	static void RegisterSelectMenu();
};
