// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF
{

namespace Private
{
	void HandleLiveCodingPatchComplete();
}

// Cache of struct data to allow for easy indexing of struct properties
struct FStructDataCache
{
	// Initialize the cache
	static void Init();

	// Destroy the cache
	static void Destroy();

	// Releases every cached struct. Runs before UObjects are purged on exit, as the Input defaults hold a UPropertyBag.
	UAF_API static void ReleaseAll();

	// Get/cache info about a struct
	UAF_API static TSharedRef<FStructDataCache> GetStructInfo(const UScriptStruct* InStruct);

	// Rebuild cached property info if the struct is currently cached; no-op otherwise.
	UAF_API static void RebuildStructInfo(const UScriptStruct* InStruct);

	// Deterministic variable GUID for a native shared variable struct member
	UAF_API static FGuid MakeVariableGuid(const FProperty* InProperty);

	// Information about an indexed property in a struct
	struct FPropertyInfo
	{
		const FProperty* Property = nullptr;
		FAnimNextParamType Type;
	};

	// Access indexed property data for members stored in variable containers; empty for an Input struct
	TConstArrayView<FPropertyInfo> GetProperties() const
	{
		return Properties;
	}

	// Whether the struct's members are Input variables (it derives from FUAFNativeInputVariablesBase)
	bool IsInputStruct() const
	{
		return bIsInputStruct;
	}

	// Defaults of an Input struct's members, sorted by offset; their live storage is in the input variable context.
	// Empty for Internal structs.
	const FInstancedPropertyBag& GetNativeInputVariableDefaults() const
	{
		return InputVariableDefaults;
	}

	// Get the scope of a member: Input for any member of an Input struct, otherwise Internal
	UAF_API EUAFVariableScope GetVariableScope(FName InVariableName) const;

private:
	friend void Private::HandleLiveCodingPatchComplete();
	template <typename ObjectType, ESPMode Mode>
	friend class SharedPointerInternals::TIntrusiveReferenceController;

	explicit FStructDataCache(const UScriptStruct* InStruct);

	void Rebuild();

	// The struct that this data is for
	TWeakObjectPtr<const UScriptStruct> WeakStruct;

	// Info about properties of a struct sorted by offset
	TArray<FPropertyInfo> Properties;

	FInstancedPropertyBag InputVariableDefaults;

	bool bIsInputStruct = false;
};

}