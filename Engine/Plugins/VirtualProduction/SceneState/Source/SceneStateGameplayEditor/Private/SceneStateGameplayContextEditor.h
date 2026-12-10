// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneStateContextEditor.h"

class UGameViewportClient;
struct FWorldContext;

namespace UE::SceneState::Editor
{

/** Context editor for gameplay elements like Actors and Actor Components */
class FGameplayContextEditor : public IContextEditor
{
public:
	//~ Begin IContextEditor
	virtual void GetContextClasses(TArray<TSubclassOf<UObject>>& OutContextClasses) const override;
	virtual TSharedPtr<SWidget> CreateViewWidget(const FContextParams& InContextParams) const override;
	//~ End IContextEditor

	/** Creates the game viewport client for the given world context, or null if there's no valid game instance in that world */
	UGameViewportClient* CreateViewportClient(FWorldContext& InWorldContext) const;
};

} // UE::SceneState::Editor
