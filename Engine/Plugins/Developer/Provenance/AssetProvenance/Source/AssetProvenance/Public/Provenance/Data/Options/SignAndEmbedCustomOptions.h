// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Options/ESignAndEmbedCustomFlags.h"

namespace UE::AssetProvenance
{
struct FSignAndEmbedCustomOptions
{
	/**
	 * Whether to read the host file back afterwards and check the signed data against it.
	 *
	 * On by default. Computing a correct binding and preserving it through being written into the bytes it covers are
	 * different things, and this is the only step that can tell them apart. Worth turning off only where the extra read
	 * measurably costs something.
	 */
	bool bVerifyAfterSigning = true;

	ESignAndEmbedCustomFlags Flags = ESignAndEmbedCustomFlags::None;
};
}
