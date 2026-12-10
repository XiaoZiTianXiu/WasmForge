// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** What the caller states about whether a recorded value may be published in emitted provenance data. */
enum class EProvenanceDataSensitivity : uint8
{
	/** The caller makes no statement about the sensitivity. The project settings decide. */
	Neutral,

	/** Never published. Stored in a backend at signing, or handled as UnstorableSensitiveData says when no service is available. */
	Sensitive,

	Count
};
}
