// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/WeakObjectPtrTemplates.h"

class UToolMenu;
class UWorld;

namespace UE::Editor::Outliner::Helpers
{
	// Snapshot the current outliner selection and dispatch to all registered section builders.
	// Call this from ModifyContextMenu / AddDynamicSection in GetSceneOutlinerInitializationOptions.
	void BuildTedsOutlinerContextMenu(UToolMenu* InMenu, TWeakObjectPtr<UWorld> World);
}
