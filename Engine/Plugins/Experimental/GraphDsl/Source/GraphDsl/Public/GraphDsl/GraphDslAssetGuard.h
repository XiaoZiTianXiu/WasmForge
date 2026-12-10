// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "GraphDsl/GraphDslError.h"
#include "Misc/Optional.h"

namespace UE::GraphDsl
{
	/**
	 * Checks, without loading anything, whether loading AssetPath would load a package the user hasn't
	 * opened: a map, a sub-object of a package that isn't fully loaded, or either one reached through a
	 * core redirect or a redirector. A path that doesn't parse as an object path is refused too, since
	 * the loader would still resolve it piece by piece.
	 *
	 * @return The refusal (asset-package-not-loaded, or asset-load-failed for a malformed path), or unset
	 *         when loading AssetPath loads no such package. An empty path is left to the loader.
	 */
	GRAPHDSL_API TOptional<FGraphDslError> CheckAssetLoadOpensNoPackage(const FString& AssetPath);
}
