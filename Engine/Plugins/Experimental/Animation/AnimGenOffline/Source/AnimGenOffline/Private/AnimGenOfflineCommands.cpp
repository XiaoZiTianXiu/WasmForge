// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCommands.h"

#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "InputCoreTypes.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCommands"

namespace UE::AnimGenOffline
{
	FAnimGenOfflineCommands::FAnimGenOfflineCommands()
		: TCommands<FAnimGenOfflineCommands>(
			"AnimGenOffline",
			LOCTEXT("AnimGenOfflineCommandsContext", "AnimGen Offline"),
			NAME_None,
			FAppStyle::GetAppStyleSetName())
	{
	}

	void FAnimGenOfflineCommands::RegisterCommands()
	{
		UI_COMMAND(GenerateAllAnimations, "Generate All Animations",
			"Generates the animations for all the outdated generated animation sections in the open sequence. Up to date sections are skipped.",
			EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Alt, EKeys::R));
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
