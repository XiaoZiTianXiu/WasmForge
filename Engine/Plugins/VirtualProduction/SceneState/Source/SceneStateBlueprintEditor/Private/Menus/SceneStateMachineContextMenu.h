// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FUICommandList;
class SGraphActionMenu;
class SWidget;

namespace UE::SceneState
{
	namespace Editor
	{
		class FSceneStateBlueprintEditor;
	}

	namespace Graph
	{
		struct FBlueprintAction_Graph;	
	}
}

namespace UE::SceneState::Editor
{

class FStateMachineContextMenu : public TSharedFromThis<FStateMachineContextMenu>
{
public:
	explicit FStateMachineContextMenu(const TSharedRef<FSceneStateBlueprintEditor>& InBlueprintEditor, const TSharedRef<SGraphActionMenu>& InGraphActionMenu);

	void BindCommands(const TSharedRef<FUICommandList>& InCommandList);

	static FName GetMenuName()
	{
		return TEXT("SceneStateMachineContextMenu");
	}

	TSharedRef<SWidget> GenerateWidget(); 

private:
	TSharedPtr<Graph::FBlueprintAction_Graph> GetSelectedGraphAction() const;

	bool CanRename() const;
	void Rename();

	bool CanDelete() const;
	void Delete();

	TWeakPtr<FSceneStateBlueprintEditor> BlueprintEditorWeak;

	TWeakPtr<SGraphActionMenu> GraphActionMenuWeak;

	TSharedRef<FUICommandList> CommandList;
};

} // UE::SceneState::Editor
