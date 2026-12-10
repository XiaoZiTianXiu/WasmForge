// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class AActor;
class ULevel;
class UToolMenu;

class ISVGImporterEditorModule : public IModuleInterface
{
	static constexpr const TCHAR* ModuleName = TEXT("SVGImporterEditor");

public:
	static bool IsLoaded()
	{
		return FModuleManager::Get().IsModuleLoaded(ModuleName);
	}

	static ISVGImporterEditorModule& Get()
	{
		return FModuleManager::Get().LoadModuleChecked<ISVGImporterEditorModule>(ModuleName);
	}

	virtual const FName GetStyleName() const = 0;

	virtual FName GetSVGImporterMenuCategoryName() const = 0;

	virtual void AddSVGActorMenuEntries(UToolMenu* InMenu, TSet<TWeakObjectPtr<AActor>> InActors) = 0;
};
