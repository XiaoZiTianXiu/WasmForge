// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/ValueOrError.h"

#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/ToolAccessMode.h"
// Kept for consumers that reach IToolsetPermissionProvider transitively through this header;
// remove once the deprecation follow-up drops the shim.
#include "ToolsetRegistry/ToolsetPermissionProvider.h"

#include "ToolsetDefinition.generated.h"

#define UE_API TOOLSETREGISTRY_API

// This is the common base class for Toolsets defined as UObjects.
// UFunctions that define tools in this class should be static functions and be marked with
//   meta = (AICallable) or meta = (AIRuntimeCallable). AIRuntimeCallable implies AICallable
//   and additionally marks the tool as safe to dispatch from a cooked/runtime build.
//   Tools may be non-static on a class that opts into IToolsetProvider::UsesInstanceDispatch or
//   IToolsetProvider::UsesInstanceArgument.
// A tool may declare how much authority it exercises with
//   meta = (AIAccessMode = "Read"|"Write"|"Execute"). This is emitted in the tool's schema as
//   annotations.accessMode so hosts can decide whether a call needs confirmation. Tools that
//   declare no mode default to "Execute" (could do just about anything).
// UFunctions which should be ignored by tools should be marked with meta = (AIIgnore)
//   in order to silence errors about invalid UFunctions
UCLASS(BlueprintType, Abstract, MinimalAPI)
class UToolsetDefinition : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

#if WITH_METADATA
	// Forward to the UE::ToolsetRegistry functions below, which are where these live now. Kept so
	// existing callers still build; a follow-up deprecates them and updates those call sites.
	static UE_API TValueOrError<bool, FString> IsFunctionAICallable(
		const TObjectPtr<const UFunction>& Function);
	static UE_API bool IsFunctionAIRuntimeCallable(const TObjectPtr<const UFunction>& Function);
	static UE_API EToolAccessMode GetFunctionAccessMode(
		const TObjectPtr<const UFunction>& Function);
#endif
};

namespace UE::ToolsetRegistry
{
	// Name of the argument that names the object a tool runs on (see IToolsetProvider::UsesInstanceArgument).
	inline constexpr const TCHAR* InstanceArgumentName = TEXT("instance");

	// Whether Function is a non-static UFunction on a class that opts into
	// IToolsetProvider::UsesInstanceArgument, so it runs on the object its "instance" argument names.
	UE_API bool TakesInstanceArgument(const UFunction* Function);

#if WITH_METADATA
	// Whether the function is tagged AICallable or AIRuntimeCallable, i.e. the author opted it in
	// as a tool. Unmarked functions are not tools and are silently ignored by discovery.
	UE_API bool IsFunctionMarkedAsTool(const TObjectPtr<const UFunction>& Function);

	// Validates a function that is marked as a tool (see IsFunctionMarkedAsTool). The manifest
	// baker pre-filters unmarked functions, so it only validates marked ones; calling this
	// directly on an unmarked function returns an Error.
	// Returns an Error if the function cannot be added to the tool and lacks the AIIgnore metadata.
	// Otherwise, returns a Value of whether or not the function can be added to the tool.
	// AIRuntimeCallable implies AICallable for this check.
	UE_API TValueOrError<bool, FString> IsFunctionAICallable(const TObjectPtr<const UFunction>& Function);

	// Whether the function is tagged AIRuntimeCallable (safe to register and dispatch in
	// cooked builds). Callers should only invoke this on functions that already passed
	// IsFunctionAICallable.
	UE_API bool IsFunctionAIRuntimeCallable(const TObjectPtr<const UFunction>& Function);

	// Returns the access mode declared by meta=(AIAccessMode="Read"|"Write"|"Execute").
	// Defaults to EToolAccessMode::Execute when the function declares no mode or declares an
	// unrecognized value (in the latter case a warning is logged). Callers should only invoke
	// this on functions that already passed IsFunctionAICallable.
	UE_API EToolAccessMode GetFunctionAccessMode(const TObjectPtr<const UFunction>& Function);
#endif
}
#undef UE_API
