// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Sensitive/EProvenanceDataSensitivity.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/** A prompt to record, and what the caller states about its sensitivity. */
struct FPromptArgs
{
	/** The prompt as recorded; sensitivity aside, the same as passing it directly. */
	FPrompt Prompt;

	/** Neutral leaves it to the project settings. */
	EProvenanceDataSensitivity Sensitivity = EProvenanceDataSensitivity::Neutral;

	/** Implicit, so callers can pass an FPrompt where FPromptArgs is expected. */
	FPromptArgs(FPrompt InPrompt, EProvenanceDataSensitivity InSensitivity = EProvenanceDataSensitivity::Neutral)
		: Prompt(MoveTemp(InPrompt))
		, Sensitivity(InSensitivity)
	{}
};
}
