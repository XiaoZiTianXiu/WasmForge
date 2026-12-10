// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigMarkingMenuUtils.h"

#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "LevelEditorMenuContext.h"
#include "LevelEditorViewport.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuContext.h"
#include "UObject/NameTypes.h"

namespace UE::AnimMarkingMenus::Private
{
	TSharedPtr<FUICommandInfo> FindControlRigCommand(FName InCommandName)
	{
		return FInputBindingManager::Get().FindCommandInContext(TEXT("ControlRigEditMode"), InCommandName);
	}

	TSharedPtr<FUICommandInfo> FindControlRigConstraintsCommand(FName InCommandName)
	{
		// FControlRigConstraintsCommands is private to ControlRigEditor, so it is looked up by name.
		return FInputBindingManager::Get().FindCommandInContext(TEXT("ControlRigConstraints"), InCommandName);
	}

	FControlRigEditMode* FindActiveControlRigEditMode(const SLevelViewport& InViewport)
	{
		FEditorModeTools* ModeTools = InViewport.GetLevelViewportClient().GetModeTools();
		if (ModeTools == nullptr)
		{
			return nullptr;
		}
		return ModeTools->GetActiveModeTyped<FControlRigEditMode>(FControlRigEditMode::ModeName);
	}

	FControlRigEditMode* FindActiveControlRigEditMode(const FToolMenuContext& InContext)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InContext);
		if (!Viewport.IsValid())
		{
			return nullptr;
		}
		return FindActiveControlRigEditMode(*Viewport);
	}

	bool ExecuteControlRigModeCommand(const FToolMenuContext& InContext, FName InCommandName)
	{
		const FControlRigEditMode* Mode = FindActiveControlRigEditMode(InContext);
		const TSharedPtr<FUICommandInfo> Command = FindControlRigCommand(InCommandName);
		if (Mode == nullptr || !Command.IsValid())
		{
			return false;
		}

		const TSharedPtr<FUICommandList> ModeBindings = Mode->GetCommandBindings();
		return ModeBindings.IsValid() && ModeBindings->TryExecuteAction(Command.ToSharedRef());
	}
}
