// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "MassCharacterClientConfig.h"
#include "UObject/NameTypes.h"

/**
 * Owns the cvar surface for per-archetype client config. Registers cvars under
 * "mass.characters.<Prefix>.*" (or "mass.characters.*" when Prefix is None) and stores the
 * per-prefix clamp ranges that the subsystem applies to client-reported values.
 * RegisterPrefix is idempotent; re-registering updates the clamp ranges (last-write-wins).
 */
class FMassCharacterCVarRegistry
{
public:
	enum class EFieldType
	{
		Int32, // int32 cvar, int32 member
		Float, // float cvar, float member
		Bool,  // int32 cvar (0 or 1), bool member
	};

	/**
	 * One descriptor per cvar in the field table. Adding a new cvar = adding one entry to
	 * GetFields(); the read/write paths derive from this struct. Type selects which member-pointer
	 * field is active: Int32 -> IntMember, Float -> FloatMember, Bool -> BoolMember.
	 */
	struct FFieldDescriptor
	{
		const TCHAR* FieldName = nullptr;
		EFieldType Type = EFieldType::Int32;
		const TCHAR* DefaultValueAsString = nullptr;
		const TCHAR* HelpText = nullptr;
		int32 FMassCharacterClientConfig::* IntMember = nullptr;
		float FMassCharacterClientConfig::* FloatMember = nullptr;
		bool FMassCharacterClientConfig::* BoolMember = nullptr;

		/** Mask-gated fields use the trait-authored value as fallback and require the client to set
		 *  the mask bit to override. Non-mask-gated fields are always written from the client value
		 *  (used for choices that have no trait fallback, e.g. bOptedIn). */
		bool bMaskGated = true;
	};

	static const TArray<FFieldDescriptor>& GetFields();

	/** Reads CVar's value via Field.Type and writes it through Field's member pointer. No-op if CVar
	 *  is null. Lets call sites consume the field table without encoding the (type, member) mapping. */
	static void ReadCVarIntoConfig(const FFieldDescriptor& Field, class IConsoleVariable* CVar, FMassCharacterClientConfig& Config);

	/** Applies fields from Source to Dest, but only the ones whose bit in Source.SetFieldsMask is set.
	 *  Used by the replication filter processor to merge client-reported overrides on top of trait
	 *  fallback values without clobbering fields the client hasn't explicitly set. */
	static void ApplyMaskedOverrides(const FMassCharacterClientConfig& Source, FMassCharacterClientConfig& Dest);

	/** Clamps Config's per-field values to the ranges registered under Prefix. Call at read time:
	 *  stored client configs are not re-clamped when RegisterPrefix tightens ranges later, so the
	 *  load-bearing clamp guard has to happen on consumption. No-op if Prefix isn't registered. */
	static void ClampToBindings(FName Prefix, FMassCharacterClientConfig& Config);

	/** Returns the bit corresponding to FieldIndex (index into GetFields()) for SetFieldsMask use. */
	static constexpr uint8 FieldBit(int32 FieldIndex) { return static_cast<uint8>(1 << FieldIndex); }

	/** Idempotent on cvar creation; subsequent calls overwrite the bindings (last-write-wins for
	 *  clamp ranges) and skip the OnPrefixRegistered broadcast.
	 *
	 *  InitialValues seeds the per-field cvar default at first registration so a trait's authored
	 *  values become the cvar default. On re-registration the registry calls Set with
	 *  ECVF_SetByConstructor priority on each cvar; this updates the live value only if no higher
	 *  priority (INI / scalability / console) has overridden it. */
	static void RegisterPrefix(const FMassCharacterClientConfigBindings& Bindings, const FMassCharacterClientConfig& InitialValues);

	/** Convenience overload: uses the FMassCharacterClientConfig hard-coded defaults. Intended for
	 *  the empty-prefix global cvar set registered at module startup, where no trait exists to
	 *  source authored values from. */
	static void RegisterPrefix(const FMassCharacterClientConfigBindings& Bindings)
	{
		RegisterPrefix(Bindings, FMassCharacterClientConfig{});
	}

	/** Catches up cvars whose [PluginCVars_*] / [ConsoleVariables] entries were applied before the
	 *  cvars were registered. Safe to call repeatedly: SetBy priorities make redundant applies a
	 *  no-op. */
	static void ApplyINIOverridesFromMergedConfigs();

	/** Module-unload teardown: unregisters cvars, clears bindings + OnPrefixRegistered. */
	static void UnregisterAll();

	/** Settings-driven entry point for projects without a Game Feature plugin. */
	static void ScanAndRegisterFromSettings();

	/** Returns true if at least one selective-replication trait was found in the config (or its
	 *  parents) and its prefix registered. Caller must apply ini overrides separately. */
	static bool RegisterPrefixesFromConfigAsset(class UMassEntityConfigAsset* ConfigAsset);

	/** Returns false if Prefix isn't registered. */
	static bool ReadConfigFromCVars(FName Prefix, FMassCharacterClientConfig& OutConfig);

	static bool TryGetBindings(FName Prefix, FMassCharacterClientConfigBindings& OutBindings);

	static TArray<FName> GetRegisteredPrefixes();

	/** Fired the first time a new prefix is registered (not on subsequent re-registrations). */
	static FSimpleMulticastDelegate& OnPrefixRegistered();

	static FString BuildCVarName(FName Prefix, const TCHAR* FieldName);

private:
	static TMap<FName, FMassCharacterClientConfigBindings>& GetRegisteredBindings();
	static FSimpleMulticastDelegate& GetPrefixRegisteredEvent();
};
