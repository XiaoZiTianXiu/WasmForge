// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

UNDOHISTORYEDITOR_API extern const FName UndoHistoryTabName;

class IUndoHistoryEditorModule : public IModuleInterface
{
public:

	static IUndoHistoryEditorModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IUndoHistoryEditorModule>("UndoHistoryEditor");
	}

	virtual void ExecuteOpenUndoHistory() = 0;
};
