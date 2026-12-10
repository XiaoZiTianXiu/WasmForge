// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"
#include "WorkflowOrientedApp/WorkflowCentricApplication.h"

class FApplicationMode;
class FString;
class IAssetEditorInstance;
class UObject;
class UPackage;

class FDynamicWindEditorModule : public IModuleInterface
{
public:

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FDynamicWindEditorModule& GetModule();

private:

	/** Injects the mass-viewer tab factory into the Skeletal Mesh Editor application mode. */
	TSharedRef<FApplicationMode> ExtendApplicationMode(const FName ModeName, TSharedRef<FApplicationMode> InMode);

	/** Binds the asset-editor-opened delegate (deferred until GEditor exists). */
	void RegisterAssetOpenedDelegate();

	/** Auto-opens the viewer tab when a wind-enabled skeletal mesh editor is opened. */
	void HandleAssetOpenedInEditor(UObject* Asset, IAssetEditorInstance* EditorInstance);

	/** Class name cached while UObject metadata is available for safe customization cleanup during shutdown. */
	FName ForceComponentClassName;

	/** Handle to the registered workflow application mode extender. */
	FWorkflowApplicationModeExtender ModeExtender;

	/** Handle to the asset-editor-opened delegate binding. */
	FDelegateHandle AssetOpenedInEditorHandle;

	/** Handle to the deferred post-engine-init binding, if we had to wait for GEditor. */
	FDelegateHandle PostEngineInitHandle;

	/** Pending one-shot ticker that invokes the viewer tab. Held so shutdown can cancel it: the lambda
	 *  lives in this module's image and would run after an unload. */
	FTSTicker::FDelegateHandle DeferredTabInvokeHandle;

	/** Application modes we injected a tab factory into, so we can remove it on shutdown. */
	TArray<TWeakPtr<FApplicationMode>> RegisteredApplicationModes;
};
