// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseCharacterFXEditorModule.h"

class FLayoutExtender;

/**
 * NOTE: If the Editor is the default editor for an asset type then this class can be simplified. Much of the
 * code is here to enable opening the editor from the content browser for some specified asset types (e.g. SkeletalMesh, StaticMesh)
 * See also the note in ExampleCharacterFXEditorSubsystem.h
  */

class FExampleCharacterFXEditorModule : public FBaseCharacterFXEditorModule
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

protected:

	// NOTE: Only necessary because we want to allow opening specific asset types from the content browser
	void RegisterMenus();
};
