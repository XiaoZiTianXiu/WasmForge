// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabFactory.h"

namespace UE::SceneState::Editor
{
	class FSceneStateBlueprintEditor;
}

namespace UE::SceneState::Editor
{

/** Base class for all Tab Factories in Scene State Blueprint Editor */
class FTabFactory : public FWorkflowTabFactory
{
public:
	explicit FTabFactory(FName InTabId, const TSharedRef<FSceneStateBlueprintEditor>& InEditor);

	TSharedPtr<FSceneStateBlueprintEditor> GetEditor() const;
};

} // UE::SceneState::Editor
