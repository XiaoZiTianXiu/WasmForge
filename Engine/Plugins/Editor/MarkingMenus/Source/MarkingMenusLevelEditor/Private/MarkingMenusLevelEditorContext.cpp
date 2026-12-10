// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenusLevelEditorContext.h"

#include "Containers/Array.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorModeManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuContext.h"
#include "Toolkits/BaseToolkit.h"
#include "Tools/Modes.h"
#include "Tools/UEdMode.h"

namespace UE::MarkingMenus::LevelEditor
{
	FOnPopulateLevelViewportMenuContext& OnPopulateLevelViewportMenuContext()
	{
		static FOnPopulateLevelViewportMenuContext Delegate;
		return Delegate;
	}

	FOnAddCamerasSequenceEntry& OnAddCamerasSequenceEntry()
	{
		static FOnAddCamerasSequenceEntry Delegate;
		return Delegate;
	}

	void AppendModeCommandLists(const FEditorModeTools& InModeTools, FToolMenuContext& OutContext)
	{
		// FEditorModeTools keeps its active-mode iteration protected, so each registered mode is looked up by ID instead.
		const UAssetEditorSubsystem* AssetEditorSubsystem = GEditor != nullptr ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (AssetEditorSubsystem == nullptr)
		{
			return;
		}

		for (const FEditorModeInfo& ModeInfo : AssetEditorSubsystem->GetEditorModeInfoOrderedByPriority())
		{
			UEdMode* Mode = InModeTools.GetActiveScriptableMode(ModeInfo.ID);
			if (Mode == nullptr)
			{
				continue;
			}

			const TSharedPtr<FModeToolkit> Toolkit = Mode->GetToolkit().Pin();
			if (Toolkit.IsValid())
			{
				OutContext.AppendCommandList(Toolkit->GetToolkitCommands());
			}
		}
	}
}
