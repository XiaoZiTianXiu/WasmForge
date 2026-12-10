// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/**
 * What a user asked a generative model to do.
 *
 * A prompt travels with the asset into every manifest built from it afterwards. A sensitive one is stored in a backend at
 * signing and only referenced by the manifest. @see FPromptArgs, FAssetProvenance_SensitiveDataSettings
 *
 * A struct rather than a plain string because a prompt is likely to gain company - a seed, a negative prompt, the
 * parameters a model was configured with - and each of those is a separate thing to record rather than more text.
 */
struct FPrompt
{
	/** The prompt as the user wrote it. An empty prompt records nothing rather than recording emptiness. */
	FString Text;

	explicit FPrompt(FString InText)
		: Text(MoveTemp(InText))
	{}
};
}
