// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class SRenderResourceViewerWidget;
class SDockTab;
class FSpawnTabArgs;

/**
 * Render Resource Viewer module
 */
class FRenderResourceViewerModule : public IModuleInterface
{
public:
	/**
	 * Called right after the module DLL has been loaded and the module object has been created
	 */
	virtual void StartupModule() override;

	/**
	 * Called before the module is unloaded, right before the module object is destroyed.
	 */
	virtual void ShutdownModule() override;

	/**
	 * Opens Render Resource Viewer and loads the specified RHI resource snapshot file. Returns true on success,
	 * or false on error (and populates OutError with the error reason).
	 */
	RENDERRESOURCEVIEWER_API bool OpenSnapshotFile(const FString& Filename, FString* OutError = nullptr);

private:
	TSharedRef<SDockTab> CreateTab(const FSpawnTabArgs& Args);

	void AssignWindow(const TSharedRef<SRenderResourceViewerWidget>& InWindow)
	{
		RenderResourceViewerWindow = InWindow;
	}

	TWeakPtr<class SRenderResourceViewerWidget> RenderResourceViewerWindow;
};
