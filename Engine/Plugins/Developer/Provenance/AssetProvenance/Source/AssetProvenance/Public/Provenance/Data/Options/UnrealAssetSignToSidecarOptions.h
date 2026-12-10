// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Options/EUnrealAssetSignToSidecarFlags.h"

namespace UE::AssetProvenance
{
/** @see IUnrealAssetProvenance::SignToSidecar */
struct FUnrealAssetSignToSidecarOptions
{
	/** Flags for signing a asset's manifest into a sidecar file. */
	EUnrealAssetSignToSidecarFlags Flags = EUnrealAssetSignToSidecarFlags::None;
};
}
