// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterCVarRegistry.h"

#include "HAL/IConsoleManager.h"
#include "MassCharacterSettings.h"
#include "MassCharacterTraits.h"
#include "MassCharacterTypes.h"
#include "MassEntityConfigAsset.h"
#include "Misc/ConfigCacheIni.h"

namespace UE::MassCharacters::Private
{
	using FFieldDescriptor = FMassCharacterCVarRegistry::FFieldDescriptor;
	using EFieldType = FMassCharacterCVarRegistry::EFieldType;

	FFieldDescriptor IntField(const TCHAR* Name, const TCHAR* Default, const TCHAR* Help, int32 FMassCharacterClientConfig::* Member)
	{
		FFieldDescriptor F;
		F.FieldName = Name;
		F.Type = EFieldType::Int32;
		F.DefaultValueAsString = Default;
		F.HelpText = Help;
		F.IntMember = Member;
		return F;
	}
	FFieldDescriptor FloatField(const TCHAR* Name, const TCHAR* Default, const TCHAR* Help, float FMassCharacterClientConfig::* Member)
	{
		FFieldDescriptor F;
		F.FieldName = Name;
		F.Type = EFieldType::Float;
		F.DefaultValueAsString = Default;
		F.HelpText = Help;
		F.FloatMember = Member;
		return F;
	}
	FFieldDescriptor BoolField(const TCHAR* Name, const TCHAR* Default, const TCHAR* Help, bool FMassCharacterClientConfig::* Member, bool bMaskGated = true)
	{
		FFieldDescriptor F;
		F.FieldName = Name;
		F.Type = EFieldType::Bool;
		F.DefaultValueAsString = Default;
		F.HelpText = Help;
		F.BoolMember = Member;
		F.bMaskGated = bMaskGated;
		return F;
	}

	void RegisterCVarsForPrefix(FName Prefix, const FMassCharacterClientConfig& InitialValues)
	{
		IConsoleManager& ConsoleManager = IConsoleManager::Get();
		for (const FFieldDescriptor& Field : FMassCharacterCVarRegistry::GetFields())
		{
			const FString Name = FMassCharacterCVarRegistry::BuildCVarName(Prefix, Field.FieldName);

			// Non-cheat so values apply in shipping builds. Support being set by scalability.
			constexpr uint32 Flags = ECVF_Scalability;
			IConsoleVariable* Existing = ConsoleManager.FindConsoleVariable(*Name);
			switch (Field.Type)
			{
				case EFieldType::Float:
				{
					const float Default = Field.FloatMember ? InitialValues.*(Field.FloatMember) : FCString::Atof(Field.DefaultValueAsString);
					if (Existing == nullptr)
					{
						ConsoleManager.RegisterConsoleVariable(*Name, Default, Field.HelpText, Flags);
					}
					else
					{
						// Re-registration: update the cvar to the new trait's value only if no
						// higher-priority Set has overridden it. SetByConstructor is the lowest
						// priority so this is a no-op against anything explicitly authored.
						Existing->Set(Default, ECVF_SetByConstructor);
					}
					break;
				}
				case EFieldType::Int32:
				{
					const int32 Default = Field.IntMember ? InitialValues.*(Field.IntMember) : FCString::Atoi(Field.DefaultValueAsString);
					if (Existing == nullptr)
					{
						ConsoleManager.RegisterConsoleVariable(*Name, Default, Field.HelpText, Flags);
					}
					else
					{
						Existing->Set(Default, ECVF_SetByConstructor);
					}
					break;
				}
				case EFieldType::Bool:
				default:
				{
					const int32 Default = Field.BoolMember ? (InitialValues.*(Field.BoolMember) ? 1 : 0) : FCString::Atoi(Field.DefaultValueAsString);
					if (Existing == nullptr)
					{
						ConsoleManager.RegisterConsoleVariable(*Name, Default, Field.HelpText, Flags);
					}
					else
					{
						Existing->Set(Default, ECVF_SetByConstructor);
					}
					break;
				}
			}
		}
	}
}

const TArray<FMassCharacterCVarRegistry::FFieldDescriptor>& FMassCharacterCVarRegistry::GetFields()
{
	using namespace UE::MassCharacters::Private;
	static const TArray<FFieldDescriptor> Fields = {
		IntField  (TEXT("MinPawnsPerClient"),          TEXT("10"),    TEXT("Floor on the number of replicated pawns per client. Selective replication will not drop below this even when significance is low."),
		           &FMassCharacterClientConfig::MinPawnsPerClient),
		IntField  (TEXT("MaxPawnsPerClient"),          TEXT("20"),    TEXT("Ceiling on the number of replicated pawns per client. Significance fights for slots between Min and Max."),
		           &FMassCharacterClientConfig::MaxPawnsPerClient),
		FloatField(TEXT("MinReplicatedTimeSeconds"),   TEXT("5.0"),   TEXT("Minimum time (seconds) a pawn stays replicated to a client once promoted. Hysteresis floor."),
		           &FMassCharacterClientConfig::MinReplicatedTimeSeconds),
		IntField  (TEXT("ProximityReplicateCount"),    TEXT("0"),     TEXT("Force-replicate the closest N entities within ProximityReplicateDistance regardless of significance. Capped at Max-Min. 0 = disabled."),
		           &FMassCharacterClientConfig::ProximityReplicateCount),
		FloatField(TEXT("ProximityReplicateDistance"), TEXT("500.0"), TEXT("Distance ceiling (cm) for ProximityReplicateCount."),
		           &FMassCharacterClientConfig::ProximityReplicateDistance),
		BoolField (TEXT("OptIn"),                      TEXT("0"),     TEXT("0 or 1. When the trait requires opt-in, 1 enables selective filtering for this client; 0 forces full replication of every pawn."),
		           &FMassCharacterClientConfig::bOptedIn, /*bMaskGated*/ false),
	};
	return Fields;
}

FString FMassCharacterCVarRegistry::BuildCVarName(FName Prefix, const TCHAR* FieldName)
{
	if (Prefix.IsNone())
	{
		return FString::Printf(TEXT("mass.characters.%s"), FieldName);
	}
	return FString::Printf(TEXT("mass.characters.%s.%s"), *Prefix.ToString(), FieldName);
}

TMap<FName, FMassCharacterClientConfigBindings>& FMassCharacterCVarRegistry::GetRegisteredBindings()
{
	static TMap<FName, FMassCharacterClientConfigBindings> Storage;
	return Storage;
}

FSimpleMulticastDelegate& FMassCharacterCVarRegistry::GetPrefixRegisteredEvent()
{
	static FSimpleMulticastDelegate Event;
	return Event;
}

FSimpleMulticastDelegate& FMassCharacterCVarRegistry::OnPrefixRegistered()
{
	return GetPrefixRegisteredEvent();
}

void FMassCharacterCVarRegistry::RegisterPrefix(const FMassCharacterClientConfigBindings& Bindings, const FMassCharacterClientConfig& InitialValues)
{
	// Listeners on OnPrefixRegistered call into UObject* state; require GT to make that safe.
	checkf(IsInGameThread(), TEXT("FMassCharacterCVarRegistry::RegisterPrefix must run on the game thread."));

	TMap<FName, FMassCharacterClientConfigBindings>& Registered = GetRegisteredBindings();
	const FName Prefix = Bindings.CVarPrefix;

	const bool bIsNewPrefix = !Registered.Contains(Prefix);

	// Last-write-wins: traits sharing a prefix may declare different ranges; the most recently
	// registered bindings entry takes effect for clamping.
	Registered.Add(Prefix, Bindings);

	// First registration creates the cvars with InitialValues as defaults; subsequent registrations
	// Set the new values at SetByConstructor priority, updating the live cvar only when nothing
	// higher (INI / scalability / console) has overridden.
	UE::MassCharacters::Private::RegisterCVarsForPrefix(Prefix, InitialValues);

	if (bIsNewPrefix)
	{
		GetPrefixRegisteredEvent().Broadcast();
	}
}

void FMassCharacterCVarRegistry::UnregisterAll()
{
	IConsoleManager& ConsoleManager = IConsoleManager::Get();
	TMap<FName, FMassCharacterClientConfigBindings>& Registered = GetRegisteredBindings();
	for (const TPair<FName, FMassCharacterClientConfigBindings>& Pair : Registered)
	{
		for (const FFieldDescriptor& Field : GetFields())
		{
			const FString Name = BuildCVarName(Pair.Key, Field.FieldName);
			ConsoleManager.UnregisterConsoleObject(*Name);
		}
	}
	Registered.Reset();
	GetPrefixRegisteredEvent().Clear();
}

void FMassCharacterCVarRegistry::ApplyINIOverridesFromMergedConfigs()
{
	// Re-applies cvars we're worried about from relevant places
	struct FSectionSource
	{
		const TCHAR* Section;
		const FString* Ini;
		EConsoleVariableFlags Priority;
	};
	const FSectionSource Sources[] = {
		{ TEXT("PluginCVars_LowPriority"),  &GEngineIni,      ECVF_SetByPluginLowPriority },
		{ TEXT("PluginCVars_HighPriority"), &GEngineIni,      ECVF_SetByPluginHighPriority },
		{ TEXT("ConsoleVariables"),         &GEngineIni,      ECVF_SetByConsoleVariablesIni },
		{ TEXT("ConsoleVariables"),         &GGameIni,        ECVF_SetByConsoleVariablesIni },
		{ TEXT("ConsoleVariables"),         &GScalabilityIni, ECVF_SetByConsoleVariablesIni },
	};

	IConsoleManager& ConsoleManager = IConsoleManager::Get();
	for (const TPair<FName, FMassCharacterClientConfigBindings>& Pair : GetRegisteredBindings())
	{
		for (const FFieldDescriptor& Field : GetFields())
		{
			const FString CVarName = BuildCVarName(Pair.Key, Field.FieldName);
			IConsoleVariable* CVar = ConsoleManager.FindConsoleVariable(*CVarName);
			if (CVar == nullptr)
			{
				continue;
			}
			for (const FSectionSource& Source : Sources)
			{
				FString Value;
				if (GConfig->GetString(Source.Section, *CVarName, Value, *Source.Ini))
				{
					CVar->Set(*Value, Source.Priority);
				}
			}
		}
	}

	// Device profile inis are applied by UDeviceProfileManager's own Set path; no catch-up needed.
}

bool FMassCharacterCVarRegistry::RegisterPrefixesFromConfigAsset(UMassEntityConfigAsset* ConfigAsset)
{
	if (ConfigAsset == nullptr)
	{
		return false;
	}

	bool bAnyRegistered = false;
	// Walk parent chain so traits inherited via FMassEntityConfig::Parent register too.
	const FMassEntityConfig* Config = &ConfigAsset->GetConfig();
	TSet<const FMassEntityConfig*> Visited;
	while (Config != nullptr && !Visited.Contains(Config))
	{
		Visited.Add(Config);
		for (UMassEntityTraitBase* Trait : Config->GetTraits())
		{
			if (UMassCharacterSelectivePawnReplicationTrait* SelectiveTrait = Cast<UMassCharacterSelectivePawnReplicationTrait>(Trait))
			{
				RegisterPrefix(SelectiveTrait->GetConfigBindings(), SelectiveTrait->MakeInitialClientConfig());
				bAnyRegistered = true;
			}
		}
		const UMassEntityConfigAsset* Parent = Config->GetParent();
		Config = Parent ? &Parent->GetConfig() : nullptr;
	}
	return bAnyRegistered;
}

void FMassCharacterCVarRegistry::ScanAndRegisterFromSettings()
{
	// LoadSynchronous on every soft-pointer config is real work; only run the full scan once.
	static bool bScanned = false;
	if (bScanned)
	{
		return;
	}
	bScanned = true;

	const UMassCharacterSettings* Settings = GetDefault<UMassCharacterSettings>();
	if (Settings == nullptr)
	{
		return;
	}

	for (const TSoftObjectPtr<UMassEntityConfigAsset>& ConfigPtr : Settings->CharacterEntityConfigsToRegister)
	{
		RegisterPrefixesFromConfigAsset(ConfigPtr.LoadSynchronous());
	}

	ApplyINIOverridesFromMergedConfigs();
}

void FMassCharacterCVarRegistry::ReadCVarIntoConfig(const FFieldDescriptor& Field, IConsoleVariable* CVar, FMassCharacterClientConfig& Config)
{
	if (CVar == nullptr)
	{
		return;
	}
	switch (Field.Type)
	{
		case EFieldType::Int32:
			if (Field.IntMember) { Config.*(Field.IntMember) = CVar->GetInt(); }
			break;
		case EFieldType::Float:
			if (Field.FloatMember) { Config.*(Field.FloatMember) = CVar->GetFloat(); }
			break;
		case EFieldType::Bool:
			if (Field.BoolMember) { Config.*(Field.BoolMember) = CVar->GetInt() != 0; }
			break;
	}
}

void FMassCharacterCVarRegistry::ApplyMaskedOverrides(const FMassCharacterClientConfig& Source, FMassCharacterClientConfig& Dest)
{
	const TArray<FFieldDescriptor>& Fields = GetFields();
	for (int32 FieldIndex = 0; FieldIndex < Fields.Num(); ++FieldIndex)
	{
		const FFieldDescriptor& Field = Fields[FieldIndex];
		if (Field.bMaskGated && (Source.SetFieldsMask & FieldBit(FieldIndex)) == 0)
		{
			continue;
		}
		switch (Field.Type)
		{
			case EFieldType::Int32:
				if (Field.IntMember) { Dest.*(Field.IntMember) = Source.*(Field.IntMember); }
				break;
			case EFieldType::Float:
				if (Field.FloatMember) { Dest.*(Field.FloatMember) = Source.*(Field.FloatMember); }
				break;
			case EFieldType::Bool:
				if (Field.BoolMember) { Dest.*(Field.BoolMember) = Source.*(Field.BoolMember); }
				break;
		}
	}
}

void FMassCharacterCVarRegistry::ClampToBindings(FName Prefix, FMassCharacterClientConfig& Config)
{
	FMassCharacterClientConfigBindings Bindings;
	if (!TryGetBindings(Prefix, Bindings))
	{
		return;
	}

	// Clamp Min first against its declared range. Cap Min at MaxPawnsPerClientRange.Max so the
	// subsequent Max clamp can satisfy Min <= Max without exceeding the upper bound.
	Config.MinPawnsPerClient = FMath::Clamp(Config.MinPawnsPerClient, Bindings.MinPawnsPerClientRange.Min, Bindings.MinPawnsPerClientRange.Max);
	Config.MinPawnsPerClient = FMath::Min(Config.MinPawnsPerClient, Bindings.MaxPawnsPerClientRange.Max);

	// Now clamp Max into its range and lift to Min so Min <= Max <= MaxRange.Max holds.
	Config.MaxPawnsPerClient = FMath::Clamp(Config.MaxPawnsPerClient, Bindings.MaxPawnsPerClientRange.Min, Bindings.MaxPawnsPerClientRange.Max);
	Config.MaxPawnsPerClient = FMath::Max(Config.MaxPawnsPerClient, Config.MinPawnsPerClient);

	Config.MinReplicatedTimeSeconds    = FMath::Clamp(Config.MinReplicatedTimeSeconds,    Bindings.MinReplicatedTimeSecondsRange.Min,    Bindings.MinReplicatedTimeSecondsRange.Max);
	Config.ProximityReplicateCount     = FMath::Clamp(Config.ProximityReplicateCount,     Bindings.ProximityReplicateCountRange.Min,     Bindings.ProximityReplicateCountRange.Max);
	Config.ProximityReplicateDistance  = FMath::Clamp(Config.ProximityReplicateDistance,  Bindings.ProximityReplicateDistanceRange.Min,  Bindings.ProximityReplicateDistanceRange.Max);

	// Proximity-forced replication never displaces the Min budget.
	const int32 ForcedCap = FMath::Max(0, Config.MaxPawnsPerClient - Config.MinPawnsPerClient);
	Config.ProximityReplicateCount = FMath::Min(Config.ProximityReplicateCount, ForcedCap);
}

bool FMassCharacterCVarRegistry::ReadConfigFromCVars(FName Prefix, FMassCharacterClientConfig& OutConfig)
{
	if (!GetRegisteredBindings().Contains(Prefix))
	{
		return false;
	}

	IConsoleManager& ConsoleManager = IConsoleManager::Get();
	for (const FFieldDescriptor& Field : GetFields())
	{
		const FString Name = BuildCVarName(Prefix, Field.FieldName);
		IConsoleVariable* CVar = ConsoleManager.FindConsoleVariable(*Name);
		ReadCVarIntoConfig(Field, CVar, OutConfig);
	}
	return true;
}

bool FMassCharacterCVarRegistry::TryGetBindings(FName Prefix, FMassCharacterClientConfigBindings& OutBindings)
{
	if (const FMassCharacterClientConfigBindings* Found = GetRegisteredBindings().Find(Prefix))
	{
		OutBindings = *Found;
		return true;
	}
	return false;
}

TArray<FName> FMassCharacterCVarRegistry::GetRegisteredPrefixes()
{
	TArray<FName> Out;
	GetRegisteredBindings().GetKeys(Out);
	return Out;
}
