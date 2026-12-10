// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaTransitionEditorModule.h"

class UAvaTransitionTree;
class UStateTree;

class FAvaTransitionEditorModule : public IAvaTransitionEditorModule
{
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

	//~ Begin IAvaTransitionEditorModule
	virtual FOnBuildDefaultTransitionTree& GetOnBuildDefaultTransitionTree() override;
	virtual void GenerateTransitionTreeOptionsMenu(UToolMenu* InMenu, IAvaTransitionBehavior* InTransitionBehavior) override;
	//~ End IAvaTransitionEditorModule

	void ValidateStateTree(UAvaTransitionTree* InTransitionTree);

	FOnBuildDefaultTransitionTree OnBuildDefaultTransitionTree;
};
