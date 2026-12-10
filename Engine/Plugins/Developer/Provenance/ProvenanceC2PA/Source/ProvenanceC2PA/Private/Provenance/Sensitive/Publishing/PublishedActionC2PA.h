// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Data/History/Actions/RecordedActionData.h"
#include "Provenance/Sensitive/Publishing/PublishedPromptC2PA.h"

namespace UE::ProvenanceC2PA
{
/** One recorded action as the manifest may state it. Holds no sensitive value. */
struct FPublishedActionC2PA
{
	/** The action's data without the custom data the plan references or leaves out. */
	FRecordedActionData Common;

	/** Where the custom data left out of Common went. */
	TArray<FString> SensitiveDataLabels;

	/** Unset when the manifest states no prompt: none was recorded, or it is left out. */
	TOptional<FPublishedPromptC2PA> Prompt;
};
}
