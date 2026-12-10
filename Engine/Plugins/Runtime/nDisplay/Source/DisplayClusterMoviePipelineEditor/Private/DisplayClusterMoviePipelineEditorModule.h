// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterMoviePipelineEditor.h"

/**
 * Display Cluster Movie Pipeline Editor module
 */
class FDisplayClusterMoviePipelineEditorModule :
	public IDisplayClusterMoviePipelineEditor
{
public:
	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterCustomLayouts();
	void UnregisterCustomLayouts();

private:
	TArray<FName> RegisteredClassLayoutNames;
	TArray<FName> RegisteredPropertyLayoutNames;
};
