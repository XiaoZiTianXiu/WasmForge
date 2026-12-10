// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequenceValidatorCommands.h"

#include "Framework/Commands/Commands.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "SequenceValidatorStyle.h"

#define LOCTEXT_NAMESPACE "SequenceValidatorCommands"

namespace UE::Sequencer
{

FSequenceValidatorCommands::FSequenceValidatorCommands()
	: TCommands<FSequenceValidatorCommands>(
			"SequenceValidator",
			LOCTEXT("SequenceValidator", "Sequence Validator"),
			NAME_None,
			FSequenceValidatorStyle::Get()->GetStyleSetName()
		)
{
}

void FSequenceValidatorCommands::RegisterCommands()
{
	UI_COMMAND(
			StartValidation, "Start Validation", 
			"Start validating the sequences in the queue",
			EUserInterfaceActionType::Button,
			FInputChord());
}

}  // namespace UE::Sequencer

#undef LOCTEXT_NAMESPACE

