// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Options/ESignAndEmbedCustomFlags.h"

namespace UE::AssetProvenance
{
/** @see IUnrealAssetEditScope::SignAsset */
struct FSignUnrealAssetOptions
{
	/** Read the package back after signing and check the manifest validates against it. @see FSignAndEmbedCustomOptions */
	bool bVerifyAfterSigning = true;

	/** @see ESignAndEmbedCustomFlags */
	ESignAndEmbedCustomFlags Flags = ESignAndEmbedCustomFlags::None;
};
}
