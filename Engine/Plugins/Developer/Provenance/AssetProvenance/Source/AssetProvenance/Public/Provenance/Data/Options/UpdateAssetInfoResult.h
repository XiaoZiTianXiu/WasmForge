// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** What IManifestBuilder::UpdateUnrealAssetInfo did with the value it was handed. */
enum class EUpdateAssetInfoResult : uint8
{
	/** The call failed. The reason is already logged. */
	Failed,

	/** The value matched what was already recorded, so nothing changed. */
	NoChange,

	/** The value differed from what was recorded, and the new value replaced it. */
	Recorded,

	Count
};
}
