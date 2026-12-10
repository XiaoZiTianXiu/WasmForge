// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateTabFactory.h"
#include "SceneStateBlueprintEditor.h"

namespace UE::SceneState::Editor
{

FTabFactory::FTabFactory(FName InTabId, const TSharedRef<FSceneStateBlueprintEditor>& InEditor)
	: FWorkflowTabFactory(InTabId, InEditor)
{
}

TSharedPtr<FSceneStateBlueprintEditor> FTabFactory::GetEditor() const
{
	return StaticCastSharedPtr<FSceneStateBlueprintEditor>(HostingApp.Pin());
}

} // UE::SceneState::Editor
