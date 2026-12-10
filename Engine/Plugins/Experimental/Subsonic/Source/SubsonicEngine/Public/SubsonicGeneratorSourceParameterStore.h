// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioParameter.h"
#include "Sound/SoundWave.h"
#include "StructUtils/PropertyBag.h"

#include "SubsonicGeneratorSourceParameterStore.generated.h"

class USoundBase;

#define UE_API SUBSONICENGINE_API

namespace UE::Subsonic
{
	struct FSubsonicParameterStore;

	// Metadata for a parameter entry, derived from Audio::FParameterInterface::FInput or
	// from the synthesized "Default" group.
	USTRUCT()
	struct FSourceParameterInfo
	{
		GENERATED_BODY()

		// Name of the associated parameter on the Sound asset (e.g., UE.Interface.NoteNumber).
		UPROPERTY()
		FName ParameterName;

#if WITH_EDITORONLY_DATA
		// Group (Typically Namespace or interface) parameter is visually displayed underneath.
		// Dot '.' qualified to signify expansion points in property/tree views.
		UPROPERTY(Transient)
		FName ParameterGroup;

		// Display name from FInput::DisplayName (or the parameter name for the 'Default' group).
		UPROPERTY(Transient)
		FText DisplayName;

		// Description from FInput::Description (empty for 'Default' group).
		UPROPERTY(Transient)
		FText Description;

		// Sort key for UI ordering within a group.
		UPROPERTY(Transient)
		int32 SortOrderIndex = 0;
#endif // WITH_EDITORONLY_DATA
	};

	// Candidate parameter exposed by the sibling Sound (or by the always-on Default group)
	// but not yet added to the parameter store. Populated by FGeneratorSourceContext::GetAvailableParameters
	// and consumed by the editor's Add Parameter menu.
	struct FAvailableSourceParameter
	{
#if WITH_EDITORONLY_DATA
		// Metadata to persist in the store when the user opts in. Carries the unsanitized
		// Sound asset parameter name (Info.ParameterName) and group name (Info.ParameterGroup).
		FSourceParameterInfo Info;
#endif // WITH_EDITORONLY_DATA

		// Default value used when seeding the bag on add. For interface entries, prefers the
		// Sound's GetAllDefaultParameters value with the registry InitValue as fallback.
		FAudioParameter InitValue;

		// Matching property-bag descriptor for the parameter.
		FPropertyBagPropertyDesc BagDesc;

		// MetaSound DataType FName for icon/color lookup in the editor menu (e.g. "Float",
		// "Trigger"). NAME_None when the type doesn't map to a registered MetaSound data type.
		FName DataType;
	};

	// Parameter store for a generator source. Holds an opt-in subset of:
	//   - the always-available "Default" built-in source parameters (Volume, PitchShift, etc.)
	//   - (Optional) Audio Parameters as defined by what is implemented on the context's sound
	USTRUCT(BlueprintType)
	struct FGeneratorSourceParameterStore
	{
		GENERATED_BODY()

		UE_API bool IsEmpty() const;

#if WITH_EDITORONLY_DATA
		// Returns the FSourceParameterInfo stored under the bag's sanitized property name,
		// or nullptr if no entry exists.
		UE_API const FSourceParameterInfo* FindParameterInfo(FName SanitizedBagName) const;
#endif // WITH_EDITORONLY_DATA

		UE_API const FInstancedPropertyBag& GetConstParameters() const;
		UE_API const TMap<FName, FSourceParameterInfo>& GetParameterInfo() const;

		// Returns true if the bag contains a property under SanitizedBagName.
		UE_API bool HasParameter(FName SanitizedBagName) const;

		// Merges this store's bag descriptors, values, and ParameterInfo entries into OutStore.
		// ParameterInfo propagates because the runtime path (transmitter dispatch) reads
		// FSourceParameterInfo::ParameterName to recover the unsanitized Sound asset parameter
		// name from the sanitized bag key. Entries on OutStore whose keys collide with this
		// store's ParameterInfo are overwritten.
		UE_API void MergeInto(FGeneratorSourceParameterStore& OutStore) const;

		// Updates the store to reflect the currently-available parameter set. Drops entries
		// whose parameter is no longer present in Available, refreshes metadata for survivors,
		// and never modifies surviving values. Returns true when anything mutated. Available
		// is keyed by the bag's sanitized property name, the same key ParameterInfo uses.
		UE_API bool RemoveStaleParameters(const TMap<FName, FAvailableSourceParameter>& Available);

#if WITH_EDITOR
		// Adds a new parameter to the opt-in set. Writes DefaultValue into the property bag
		// under Desc.Name (the bag's sanitized identifier) and records Info under the same
		// key in ParameterInfo, stamping Info.ParameterName = ParamName (the Sound asset's
		// unsanitized parameter name). Returns false if Desc.Name is already present in the
		// bag, if the descriptor is invalid, or if ParamName is None.
		UE_INTERNAL UE_API bool AddParameter(FName ParamName, const FSourceParameterInfo& Info, const FPropertyBagPropertyDesc& Desc, const FAudioParameter& DefaultValue);
		UE_INTERNAL UE_API FInstancedPropertyBag& GetParameters();
		UE_INTERNAL UE_API static FName GetParametersPropertyName();

		// Removes the entry stored under SanitizedBagName from both the bag and ParameterInfo.
		// Returns false if no such entry exists.
		UE_INTERNAL UE_API bool RemoveParameter(FName SanitizedBagName);
#endif // WITH_EDITOR

		UE_INTERNAL UE_API void SetParameterInfo(TMap<FName, FSourceParameterInfo> NewInfo);

		// Bag of values for the user-added parameters, keyed by the bag's sanitized
		// property name. Schema is amended by AddParameter / RemoveParameter /
		// RemoveStaleParameters. Users edit values in the details panel.
		UPROPERTY(EditAnywhere, Category = "Parameters")
		FInstancedPropertyBag Parameters;

	private:
		// Per-parameter metadata for entries in `Parameters`, keyed by the bag's
		// sanitized property name (FPropertyBagPropertyDesc::Name).
		UPROPERTY()
		TMap<FName, FSourceParameterInfo> ParameterInfo;
	};

	// Pairs a USoundWave with the parameter store consumed by the generator-source action.
	USTRUCT(BlueprintType)
	struct FGeneratorSourceContext
	{
		GENERATED_BODY()

		// SoundWave to play. May be a plain USoundWave or a UMetaSoundSource.
		UPROPERTY(EditAnywhere, Category = "Subsonic")
		TObjectPtr<USoundWave> Sound;

		// Opt-in parameter store: the always-on "Default" built-in source parameters plus any
		// parameters exposed by the referenced Sound. Both are classified solely by the
		// parameter name's namespace prefix (or NAME_None for namespaceless entries).
		UPROPERTY(EditAnywhere, Category = "Parameters")
		FGeneratorSourceParameterStore SourceParameters;

#if WITH_EDITOR
		// Returns the candidate parameters not yet added, grouped by group name. Always includes
		// a "Default" group regardless of Sound type; Audio Parameters are only available if the
		// sibling 'Sound' reference has any exposed.  Each inner array is sorted by SortOrderIndex.
		UE_API TMap<FName, TArray<FAvailableSourceParameter>> GetAvailableParameters() const;

		// Checks what parameters are available/valid given the referenced Sound asset and removes any stale parameters.
		UE_INTERNAL UE_API bool RemoveStaleParameters();

		// Refreshes the editor-only metadata fields on each ParameterInfo entry against
		// the metadata exposed by the current Sound's implemented interfaces and the
		// Default group. Leaves ParameterName untouched (that field is serialized).
		UE_INTERNAL UE_API void RepopulateInterfaceParameterMetadata();

		// Resolves the current default value for ParamName. For interface params, prefers
		// Sound->GetAllDefaultParameters and falls back to the registry's FInput::InitValue.
		// For Default-group params, returns the corresponding entry from the built-in signature.
		// Returns false if no source supplies a value.
		UE_INTERNAL UE_API bool ResolveDefaultValue(FName ParamName, FAudioParameter& OutValue) const;
#endif // WITH_EDITOR
	};
} // namespace UE::Subsonic

#undef UE_API
