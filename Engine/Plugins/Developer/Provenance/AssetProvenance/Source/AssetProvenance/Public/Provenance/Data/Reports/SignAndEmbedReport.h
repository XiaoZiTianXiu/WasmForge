// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/**
 * What one signature cost, measured as it was written.
 *
 * Reported rather than only logged because the growth of a chain is a property no single signature can state: telling
 * linear growth from exponential needs two of these to compare. @see IUnrealAssetEditScope::SignAsset.
 *
 * Says nothing about how the history is carried, because that is each standard's own business. What every standard has
 * in common is that the asset stores some provenance data and the package sets aside room for it.
 */
struct FSignAndEmbedReport
{
	/** The signed record now bound to the asset's own bytes, padded to the placeholder it was reserved against. */
	uint64 SignedManifestSize = 0;

	/** Everything the asset stores about its provenance: the history it carries forward, and anything not yet signed. */
	uint64 StoredProvenanceSize = 0;

	/**
	 * What the package set aside for StoredProvenanceSize.
	 *
	 * Estimated before that size could be known, so the difference between the two is how far the estimate overshot.
	 * Never smaller: data that did not fit is signed again against a bigger reservation rather than squeezed in.
	 */
	uint64 ReservedSize = 0;
};
}
