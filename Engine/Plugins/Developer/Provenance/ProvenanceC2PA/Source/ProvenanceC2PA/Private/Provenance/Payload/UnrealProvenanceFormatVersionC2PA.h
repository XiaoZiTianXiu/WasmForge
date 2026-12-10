// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "UnrealProvenanceFormatVersionC2PA.generated.h"

/** How the Unreal data recorded into a manifest is put together. */
UENUM()
enum class EUnrealProvenanceFormatVersionC2PA : uint8
{
	/** The initial version. */
	V1 = 1,

	Last UMETA(Hidden)
};
constexpr EUnrealProvenanceFormatVersionC2PA CurrentUnrealProvenanceFormatVersionC2PA =
	static_cast<EUnrealProvenanceFormatVersionC2PA>(static_cast<uint8>(EUnrealProvenanceFormatVersionC2PA::Last) - 1);
