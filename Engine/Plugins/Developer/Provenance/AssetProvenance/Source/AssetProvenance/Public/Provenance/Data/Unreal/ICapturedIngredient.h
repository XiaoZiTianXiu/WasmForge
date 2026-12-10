// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

namespace UE::AssetProvenance
{
/**
 * One asset's provenance data, captured so that another asset can record it as an ingredient.
 *
 * A fixed version of that asset rather than a live reference to it: a reference to an ingredient is a digest of its
 * provenance data, so what is captured here has to be something that will not change afterwards. 
 * @see IDataProvenance::CaptureAsIngredient, which is what produces one and which refuses an asset holding unsigned
 * changes for exactly that reason.
 */
class ICapturedIngredient
{
public:

	/**
	 * @return Whether the asset this was captured from has moved on since - either it has recorded an edit that no
	 * signature covers yet, or it no longer exists. Once true, stays true: a fresher capture is now obtainable and
	 * this one no longer describes the asset's current version, even across a later re-sign.
	 */
	virtual bool IsStale() const = 0;

	/** @return A copy of the captured provenance data, or empty once stale. Meaningful only to the standard that produced it. */
	virtual TArray<uint8> GetExportData() const = 0;

	virtual ~ICapturedIngredient() = default;
};
}
