// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterLightCardEditor.h"

class FDisplayClusterLightCardEditor;

/**
 * Display Cluster editor module
 */
class FDisplayClusterLightCardEditorModule :
	public IDisplayClusterLightCardEditor
{
public:
	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	
	virtual void ShowLabels(const FLabelArgs& InArgs) override;
	virtual UDisplayClusterStageActorTemplate* GetDefaultLightCardTemplate() const override;

	/** The loaded module, or null (e.g. during shutdown). */
	static FDisplayClusterLightCardEditorModule* GetLoaded();

	/** Tracks an open Light Card Editor until it is destroyed. */
	void RegisterLightCardEditor(const TSharedRef<FDisplayClusterLightCardEditor>& InLightCardEditor);

	/** Forgets Light Card Editors that have been destroyed. */
	void PruneLightCardEditors();

	/** The open Light Card Editors, oldest first. */
	TArray<TSharedRef<FDisplayClusterLightCardEditor>> GetLightCardEditors();
	
private:
	void RegisterSettings();
	void UnregisterSettings();

	void RegisterDetailCustomizations();
	void UnregisterDetailCustomizations();

	void RegisterOperatorApp();
	void UnregisterOperatorApp();
	
	void HandleModuleChanged(FName InModuleName, EModuleChangeReason InChangeReason);
	
private:
	/** Stores a list of class names that custom layouts have been registered for */
	TArray<FName> RegisteredClassLayoutNames;

	FDelegateHandle ModuleChangedHandle;
	FDelegateHandle OperatorAppHandle;

	/** Light Card Editor instances (one per open In-Camera VFX panel); they aren't owned here */
	TArray<TWeakPtr<FDisplayClusterLightCardEditor>> LightCardEditors;
};
