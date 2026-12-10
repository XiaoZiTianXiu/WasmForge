// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/PropertyBag.h"

#include "SubsonicParameterStore.generated.h"

#define UE_API SUBSONICCORE_API


#if WITH_EDITORONLY_DATA
// Editor-only access tag for a parameter inside an FSubsonicParameterStore. Drives
// the cook-time strip implemented by FSubsonicParameterStore::Serialize: parameters
// flagged `Public` survive into cooked builds and are mutable by runtime callers
// (Blueprint, Verse, native); parameters flagged `Private` (the default) are
// pruned from the runtime bag during cook and only exist as edit-time binding
// targets. The flag itself is editor-only metadata and is not present at runtime.
UENUM()
enum class ESubsonicParameterAccess : uint8
{
	Private,
	Public
};
#endif // WITH_EDITORONLY_DATA

namespace UE::Subsonic
{
	// A parameter store backed by FInstancedPropertyBag. In the editor the store
	// holds every authored parameter alongside an editor-only ESubsonicParameterAccess
	// per name. At cook time, FSubsonicParameterStore::Serialize prunes any parameter
	// whose access is not `Public` from the bag before writing, so cooked builds only
	// see Public parameters and runtime mutability is implicit (a parameter present
	// at runtime IS Public).
	USTRUCT(BlueprintType)
	struct FSubsonicParameterStore
	{
		GENERATED_BODY()

		// Returns true if the bag contains a property under SanitizedBagName.
		UE_API bool HasParameter(FName SanitizedBagName) const;

		// Removes the property stored under SanitizedBagName from the bag.
		UE_API void RemoveParameter(FName SanitizedBagName);

		UE_API void Reset();
		UE_API bool IsEmpty() const;

		UE_API const FInstancedPropertyBag& GetConstParameters() const;

		UE_API FInstancedPropertyBag& GetParameters();

		UE_API static FName GetParameterAccessPropertyName();
		UE_API static FName GetParametersPropertyName();

#if WITH_EDITORONLY_DATA
		// Returns the access level for the entry stored under the bag's sanitized
		// property name (FPropertyBagPropertyDesc::Name). Parameters not explicitly
		// tracked default to `Private`. Callers holding a user-authored parameter
		// name should pass it through FInstancedPropertyBag::SanitizePropertyName first.
		UE_API ESubsonicParameterAccess GetParameterAccess(FName SanitizedBagName) const;

		// Sets the access level for the entry stored under SanitizedBagName. No-ops
		// when the bag does not contain a property matching SanitizedBagName.
		UE_API void SetParameterAccess(FName SanitizedBagName, ESubsonicParameterAccess Access);

		// Iterates every parameter in the runtime bag, pairing each FPropertyBagPropertyDesc
		// with its ESubsonicParameterAccess looked up from the editor-only ParameterAccess
		// map (parameters without an entry default to `Private`).
		UE_API void ForEachParameter(TFunctionRef<void(const FPropertyBagPropertyDesc&, ESubsonicParameterAccess Access)> Func) const;
#endif // WITH_EDITORONLY_DATA

		// Overlay: each property in Other is added to this store, overriding any
		// existing value with the same name.
		UE_API void MergeFrom(const FSubsonicParameterStore& Other);

		// Returns the bag's property descriptor for SanitizedBagName, or nullptr if absent.
		UE_API const FPropertyBagPropertyDesc* FindPropertyDescByName(FName SanitizedBagName) const;

		// Sets a parameter by name from an arbitrary FProperty + value address.
		// Adds the property to the bag if it is not already present, using the
		// source property's type. Lets callers grow the bag as a sparse overlay
		// without having to pre-seed every slot.
		UE_API EPropertyBagResult SetValue(FName Name, const FProperty* SourceProperty, const void* SourceContainerAddress);

		// Custom serializer. On cook saves, prunes any parameter from the runtime
		// `Parameters` bag whose ESubsonicParameterAccess is not `Public`, so cooked
		// builds only ship Public parameters. All other archives (in-editor save,
		// load, transient, duplication) fall back to default tagged-property
		// serialization.
		UE_API bool Serialize(FArchive& Ar);

	private:
		// Parameters available for modification via Blueprint, Verse, or native code
		// at runtime.  Also participates in edit-time binding propagation.
		UPROPERTY(EditAnywhere, Category = "Parameters")
		FInstancedPropertyBag Parameters;

#if WITH_EDITORONLY_DATA
		// Per-parameter access level keyed by FInstancedPropertyBag's sanitized
		// property name (so an authored "My.Param" lands here as "My_Param", matching
		// FPropertyBagPropertyDesc::Name). Parameters absent from this map default
		// to `Private` (see GetParameterAccess). Private parameters are stripped
		// from `Parameters` at cook time by Serialize.
		UPROPERTY(EditAnywhere, Category = "Parameters")
		TMap<FName, ESubsonicParameterAccess> ParameterAccess;
#endif // WITH_EDITORONLY_DATA
	};
} // namespace UE::Subsonic

template <>
struct TStructOpsTypeTraits<UE::Subsonic::FSubsonicParameterStore> : public TStructOpsTypeTraitsBase2<UE::Subsonic::FSubsonicParameterStore>
{
	enum
	{
		WithSerializer = true,
	};
};

#undef UE_API
