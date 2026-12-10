// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::ProvenanceC2PA
{
/** Which kind of recorded value may be sensitive. Decides how it is collected, stored and described by its external reference. */
enum class ESensitiveItemKindC2PA : uint8
{
	/** An AI action's prompt. Collected as an FPrompt and stored as a string. */
	Prompt,

	/** One entry of an action's or an ingredient's custom data. Collected as an FRawInstancedStruct and stored as a blob. */
	CustomData,

	Count
};
}
