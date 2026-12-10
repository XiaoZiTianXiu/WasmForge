// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterEditor.h"


/**
 * Display Cluster editor module
 */
class FDisplayClusterEditorModule :
	public IDisplayClusterEditor
{
public:
	FDisplayClusterEditorModule();

public:
	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

protected:
	void RegisterSettings();
	void UnregisterSettings();

private:
	const FName Container;
	const FName Category;
	const FName Section;
};
