// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::AssetProvenance
{
/**
 * Which generative model performed an action.
 *
 * Both fields are free text that nothing resolves or verifies, so this identifies a model to a person reading the
 * manifest rather than to a machine looking one up.
 */
struct FAIModelInfo
{
	/** What the model is called, for a person to read. */
	FString ModelName;

	/**
	 * Names the exact model, ideally in a form something else could resolve.
	 *
	 * A URI or a package URL, e.g. "pkg:huggingface/meta-llama/Llama-2-70b-chat-hf@main". Only a convention: no
	 * particular scheme is required and none is checked.
	 */
	FString ModelIdentifier;

	friend bool operator==(const FAIModelInfo& InLeft, const FAIModelInfo& InRight)
	{
		return InLeft.ModelName == InRight.ModelName && InLeft.ModelIdentifier == InRight.ModelIdentifier;
	}
};
}
