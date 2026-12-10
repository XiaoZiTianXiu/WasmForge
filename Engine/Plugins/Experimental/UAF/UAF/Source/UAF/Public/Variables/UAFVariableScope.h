// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "UAFVariableScope.generated.h"

// Declared scope of a UAF export - a variable, or a graph/function entry point. The scope
// determines who can reach the export and, for variables, what its storage lifetime is bound to.
// Exports with no external-input concept (graphs, functions) use Internal/Local only.
// Entry comments double as the editor tooltips (UHT harvests them as ToolTip metadata), so they
// stay user-facing. Storage lifetime: Input variables live in the root input variable context;
// Internal/Parameter/Local variables live on the asset instance chain.
UENUM(BlueprintType)
enum class EUAFVariableScope : uint8
{
	// Readable and writable from outside UAF (e.g. gameplay through the UAF component). Read-only inside UAF.
	Input UMETA(DisplayName = "Input"),

	// Usable by other UAF assets in the same asset tree, but not from outside UAF.
	Internal UMETA(DisplayName = "Internal"),

	// Visible only inside the defining asset.
	Local UMETA(DisplayName = "Local"),

	// Animation writes; gameplay reads the last completed evaluation. Resets with the running System.
	Output UMETA(DisplayName = "Output"),

	// Like Internal, but also exposed as a bindable input on the nodes that instance this asset, so each node can give its instance its own value.
	Parameter UMETA(DisplayName = "Parameter"),
};

namespace UE::UAF
{

// True if the scope is visible to UAF assets other than the one that defined it.
// This scope compiles as the "public" property flag.
inline bool IsCrossAssetVisible(EUAFVariableScope InScope)
{
	return InScope != EUAFVariableScope::Local;
}

// True if the scope is accessible from outside UAF (component API).
inline bool IsExternallyAccessible(EUAFVariableScope InScope)
{
	return InScope == EUAFVariableScope::Input || InScope == EUAFVariableScope::Output;
}

// Only Input storage accepts gameplay writes.
inline bool IsExternallyWritable(EUAFVariableScope InScope)
{
	return InScope == EUAFVariableScope::Input;
}

inline bool IsAnimationWritable(EUAFVariableScope InScope)
{
	return InScope == EUAFVariableScope::Output || InScope == EUAFVariableScope::Internal || InScope == EUAFVariableScope::Local || InScope == EUAFVariableScope::Parameter;
}

/**
 * True if the scope is exposed as a bindable input on the nodes that instance the defining asset.
 * In every other respect a Parameter behaves as Internal.
 */
inline bool IsParameter(EUAFVariableScope InScope)
{
	return InScope == EUAFVariableScope::Parameter;
}

} // namespace UE::UAF
