// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
class AActor;
class FExtender;
class FUICommandList;
#endif

class FLightWeightInstancesEditorModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

protected:
	// Adds new menu options related to LWIs
	void AddLevelViewportMenuExtender();

	// Cleanup menu options related to LWIs
	void RemoveLevelViewportMenuExtender();

#if WITH_EDITOR
	TSharedRef<FExtender> CreateLevelViewportContextMenuExtender(const TSharedRef<FUICommandList> CommandList, const TArray<AActor*> InActors);

	// Converts InActors to light weight instances. InActors must all be the same type or conversion won't occur
	void ConvertActorsToLWIsUIAction(const TArray<AActor*> InActors) const;

	// Delegates
	FDelegateHandle LevelViewportExtenderHandle;
#endif
};
