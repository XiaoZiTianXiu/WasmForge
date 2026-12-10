// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "USDDuplicateType.generated.h"

/**
 * Describes the different types of "prim duplication" operations we support with UsdUtils::DuplicatePrims
 */
UENUM(BlueprintType)
enum class EUsdDuplicateType : uint8
{
	/** Generate a flattened duplicate of the composed prim onto the current edit target */
	FlattenComposedPrim,
	/** Duplicate the prim's specs on the current edit target only */
	SingleLayerSpecs,
	/** Duplicate each of the prim's specs across the entire stage */
	AllLocalLayerSpecs,
};
