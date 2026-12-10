// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicGeneratorSourceParameterStore.h"

#include "AudioParameter.h"
#include "IAudioParameterInterfaceRegistry.h"
#include "MetasoundDataReference.h"
#include "MetasoundFrontendDataTypeRegistry.h"
#include "MetasoundLiteral.h"
#include "MetasoundPrimitives.h"
#include "MetasoundTrigger.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "SubsonicBuiltInParameters.h"
#include "SubsonicParameterStore.h"

namespace UE::Subsonic
{
	namespace GeneratorSourceParameterStorePrivate
	{
		// Group name for the always-on built-in source parameters.
		static const FLazyName DefaultGroup("Default");

		static EPropertyBagPropertyType MapAudioParamTypeToBagType(EAudioParameterType InType)
		{
			switch (InType)
			{
				case EAudioParameterType::Float:   return EPropertyBagPropertyType::Float;
				case EAudioParameterType::Integer: return EPropertyBagPropertyType::Int32;
				case EAudioParameterType::Boolean: return EPropertyBagPropertyType::Bool;
				case EAudioParameterType::String:  return EPropertyBagPropertyType::String;
				case EAudioParameterType::Object:  return EPropertyBagPropertyType::Object;
				case EAudioParameterType::None:
				default:                           return EPropertyBagPropertyType::None;
			}
		}

		// Maps a MetaSound DataType's PreferredLiteralType to the matching property-bag value
		// type. This is the canonical mapping for interface inputs - the registry knows the
		// real type of "Int32", "Bool", "WaveAsset", etc., regardless of whether the interface
		// declared a populated InitValue. Returns None for types we don't surface yet (arrays,
		// enums, Trigger, Invalid).
		static EPropertyBagPropertyType MapMetasoundLiteralTypeToBagType(Metasound::ELiteralType InType)
		{
			using namespace Metasound;
			switch (InType)
			{
				case ELiteralType::Boolean:      return EPropertyBagPropertyType::Bool;
				case ELiteralType::Integer:      return EPropertyBagPropertyType::Int32;
				case ELiteralType::Float:        return EPropertyBagPropertyType::Float;
				case ELiteralType::String:       return EPropertyBagPropertyType::String;
				case ELiteralType::UObjectProxy: return EPropertyBagPropertyType::Object;
				case ELiteralType::None:         return EPropertyBagPropertyType::Float;
				default:                         return EPropertyBagPropertyType::None;
			}
		}

		// Returns the bag type for an interface input. Prefers the MetaSound DataType registry's
		// PreferredLiteralType (canonical: knows the real type of "Int32", "Bool", "WaveAsset"
		// regardless of how InitValue was populated) and falls back to the FAudioParameter's
		// EAudioParameterType only when the registry can't supply a mapping.
		static EPropertyBagPropertyType ResolveInterfaceBagType(const Audio::FParameterInterface::FInput& Input)
		{
			Metasound::Frontend::FDataTypeRegistryInfo Info;
			if (!Input.DataType.IsNone()
				&& Metasound::Frontend::IDataTypeRegistry::Get().GetDataTypeInfo(Input.DataType, Info))
			{
				const EPropertyBagPropertyType FromRegistry = MapMetasoundLiteralTypeToBagType(Info.PreferredLiteralType);
				if (FromRegistry != EPropertyBagPropertyType::None)
				{
					return FromRegistry;
				}
			}
			return MapAudioParamTypeToBagType(Input.InitValue.ParamType);
		}

		// Returns the UClass to use when constructing an Object-typed FPropertyBagPropertyDesc
		// for a parameter whose MetaSound DataType is DataType. Falls back to UObject when the
		// DataType isn't registered or doesn't carry a proxy generator class.
		static const UObject* ResolveObjectDescriptorClass(FName DataType)
		{
			Metasound::Frontend::FDataTypeRegistryInfo Info;
			if (!DataType.IsNone()
				&& Metasound::Frontend::IDataTypeRegistry::Get().GetDataTypeInfo(DataType, Info)
				&& Info.ProxyGeneratorClass)
			{
				return Info.ProxyGeneratorClass;
			}
			return UObject::StaticClass();
		}

		// Maps an EAudioParameterType to the MetaSound DataType FName the editor menu uses for
		// icon/color lookup. Returns NAME_None for types that don't have a registered MetaSound
		// data type counterpart (Object, *Array, etc.); the editor falls back to a generic icon.
		static FName MapAudioParamTypeToMetasoundDataType(EAudioParameterType InType)
		{
			switch (InType)
			{
				case EAudioParameterType::Float:   return Metasound::GetMetasoundDataTypeName<float>();
				case EAudioParameterType::Integer: return Metasound::GetMetasoundDataTypeName<int32>();
				case EAudioParameterType::Boolean: return Metasound::GetMetasoundDataTypeName<bool>();
				case EAudioParameterType::String:  return Metasound::GetMetasoundDataTypeName<FString>();
				case EAudioParameterType::Trigger: return Metasound::GetMetasoundDataTypeName<Metasound::FTrigger>();
				case EAudioParameterType::None:    return Metasound::GetMetasoundDataTypeName<float>();
				default:                           return NAME_None;
			}
		}

		// Built-in source-parameter signature surfaced as the "Default" group in the menu.
		static const TArray<FAudioParameter>& GetDefaultGeneratorSourceSignature()
		{
			auto MakeSignature = []()
			{
				return TArray<FAudioParameter>
				{
					FAudioParameter(BuiltInParameters::Volume,         0.0f),
					FAudioParameter(BuiltInParameters::PitchShift,     0.0f),
					FAudioParameter(BuiltInParameters::HighpassCutoff, 0.0f),
					FAudioParameter(BuiltInParameters::LowpassCutoff,  0.0f),
					FAudioParameter(BuiltInParameters::FadeOutTime,    0.0f),
				};
			};
			static TArray<FAudioParameter> DefaultParams = MakeSignature();
			return DefaultParams;
		}

		static void SetDefaultValue(FName PropertyName, const FAudioParameter& Param, FInstancedPropertyBag& OutBag)
		{
			switch (Param.ParamType)
			{
			case EAudioParameterType::Float:
			case EAudioParameterType::None:
				OutBag.SetValueFloat(PropertyName, Param.FloatParam);
				break;
			case EAudioParameterType::Integer:
				OutBag.SetValueInt32(PropertyName, Param.IntParam);
				break;
			case EAudioParameterType::Boolean:
				OutBag.SetValueBool(PropertyName, Param.BoolParam);
				break;
			case EAudioParameterType::String:
				OutBag.SetValueString(PropertyName, Param.StringParam);
				break;
			case EAudioParameterType::Object:
				OutBag.SetValueObject(PropertyName, Param.ObjectParam);
				break;
			default:
				break;
			}
		}

		// Walks the audio parameter interface registry and invokes Callback for every input on every interface the Sound implements.
		static void IterateSoundImplementedInputs(const USoundBase* Sound, TFunctionRef<void(FName InterfaceName, const Audio::FParameterInterface::FInput& Input)> Callback)
		{
			if (Sound)
			{
				Audio::IAudioParameterInterfaceRegistry::Get().IterateInterfaces([&](Audio::FParameterInterfacePtr Interface)
				{
					if (Sound->ImplementsParameterInterface(Interface))
					{
						const FName InterfaceName = Interface->GetName();
						for (const Audio::FParameterInterface::FInput& Input : Interface->GetInputs())
						{
							Callback(InterfaceName, Input);
						}
					}
				});
			}
		}

		// Collects every (de-duplicated) candidate parameter into a map keyed by the bag's
		// sanitized property name (matches FPropertyBagPropertyDesc::Name). Grouping for
		// every entry is the parameter name's namespace prefix ("Foo" for "Foo.Bar";
		// NAME_None for bare names); interface membership is not a separate grouping
		// concept. Always seeds the always-on Default group first so any later collision
		// (e.g., a graph input named "Volume") is suppressed in favor of the Default
		// entry. The audio-parameter-interface registry is consulted as a metadata
		// enrichment source (richer DataType, Description, SortOrderIndex, proxy class)
		// and as a completeness fallback for interface-declared inputs the Sound's
		// runtime input map doesn't surface.
		static TMap<FName, FAvailableSourceParameter> CollectAvailableParameters(const USoundBase* Sound)
		{
			TMap<FName, FAvailableSourceParameter> Result;

			// Pass 1: "Default" group - always present, independent of Sound reference existing or supporting input parameters.
			{
				int32 DeclarationOrder = 0;
				for (const FAudioParameter& Param : GetDefaultGeneratorSourceSignature())
				{
					const FName ParamName = Param.ParamName;
					if (ParamName.IsNone())
					{
						++DeclarationOrder;
						continue;
					}

					const EPropertyBagPropertyType BagType = MapAudioParamTypeToBagType(Param.ParamType);
					if (BagType == EPropertyBagPropertyType::None)
					{
						++DeclarationOrder;
						continue;
					}

					FAvailableSourceParameter Entry;

#if WITH_EDITORONLY_DATA
					Entry.Info.ParameterName = ParamName;
					Entry.Info.ParameterGroup = DefaultGroup;
					Entry.Info.DisplayName = FText::FromName(ParamName);
					Entry.Info.Description = FText::GetEmpty();
					Entry.Info.SortOrderIndex = DeclarationOrder++;
#endif // WITH_EDITORONLY_DATA

					Entry.InitValue = Param;
					Entry.BagDesc = FPropertyBagPropertyDesc(
						FInstancedPropertyBag::SanitizePropertyName(ParamName),
						BagType);
					Entry.DataType = MapAudioParamTypeToMetasoundDataType(Param.ParamType);
					const FName SanitizedKey = Entry.BagDesc.Name;
					Result.Add(SanitizedKey, MoveTemp(Entry));
				}
			}

			if (!Sound)
			{
				return Result;
			}

			TArray<FAudioParameter> SoundParams;
			Sound->GetAllDefaultParameters(SoundParams);

			// Snapshot every implemented interface's inputs into a name -> FInput lookup.
			// Hold a strong ref to each interface for the lifetime of this function so the
			// cached FInput pointers stay valid past the registry's IterateInterfaces callback
			// (FParameterInterfacePtr is a TSharedPtr; the registry hands them in by value).
			TArray<Audio::FParameterInterfacePtr> KeptInterfaces;
			TMap<FName, const Audio::FParameterInterface::FInput*> RegistryByName;
			Audio::IAudioParameterInterfaceRegistry::Get().IterateInterfaces([&KeptInterfaces, &RegistryByName, Sound](Audio::FParameterInterfacePtr Interface)
			{
				if (!Sound->ImplementsParameterInterface(Interface))
				{
					return;
				}
				KeptInterfaces.Add(Interface);
				for (const Audio::FParameterInterface::FInput& Input : Interface->GetInputs())
				{
					RegistryByName.Add(Input.InitValue.ParamName, &Input);
				}
			});

			// Builds one FAvailableSourceParameter from (ParamName, InitValue, optional
			// registry entry, bag type, fallback sort index). The namespace component of
			// ParamName drives grouping; the registry entry, when present, supplies richer
			// metadata than the FAudioParameter alone carries.
			auto BuildEntry = [](
				FName ParamName,
				const FAudioParameter& InitValue,
				const Audio::FParameterInterface::FInput* RegistryInput,
				EPropertyBagPropertyType BagType,
				int32 FallbackSortOrder) -> FAvailableSourceParameter
			{
				FName Namespace;
				FName LeafName;
				Audio::FParameterPath::SplitName(ParamName, Namespace, LeafName);

				// Object descriptors carry the proxy generator class so the asset picker
				// filters to compatible UObject subclasses (e.g. USoundWave for a WaveAsset
				// input). Fall back to UObject when no registry entry is available, which
				// shows all UObjects in the picker (still functional, just unfiltered).
				const UObject* ValueClass = nullptr;
				if (BagType == EPropertyBagPropertyType::Object)
				{
					ValueClass = (RegistryInput && !RegistryInput->DataType.IsNone())
						? ResolveObjectDescriptorClass(RegistryInput->DataType)
						: UObject::StaticClass();
				}

				FAvailableSourceParameter Entry;

#if WITH_EDITORONLY_DATA
				Entry.Info.ParameterName = ParamName;
				Entry.Info.ParameterGroup = Namespace;
				Entry.Info.DisplayName = FText::FromName(LeafName);
				Entry.Info.Description = RegistryInput ? RegistryInput->Description : FText::GetEmpty();
				Entry.Info.SortOrderIndex = RegistryInput ? RegistryInput->SortOrderIndex : FallbackSortOrder;
#endif // WITH_EDITORONLY_DATA

				Entry.InitValue = InitValue;
				Entry.BagDesc = FPropertyBagPropertyDesc(
					FInstancedPropertyBag::SanitizePropertyName(ParamName),
					BagType,
					ValueClass);
				// Prefer the registry's exact MetaSound DataType FName for icon lookup; fall
				// back to the generic mapping when no registry entry exists or it didn't
				// declare a DataType (older interfaces, or types that share an
				// EAudioParameterType across registrations).
				Entry.DataType = (RegistryInput && !RegistryInput->DataType.IsNone())
					? RegistryInput->DataType
					: MapAudioParamTypeToMetasoundDataType(InitValue.ParamType);
				return Entry;
			};

			// Pass 2: Sound's surfaced inputs in declared order. Bag type uses the
			// registry's PreferredLiteralType when available (canonical for interface inputs;
			// knows real types like Trigger or WaveAsset regardless of InitValue's coarser
			// EAudioParameterType) and falls back to the FAudioParameter's type otherwise.
			int32 DeclarationOrder = 0;
			for (const FAudioParameter& SoundParam : SoundParams)
			{
				const FName ParamName = SoundParam.ParamName;
				if (ParamName.IsNone())
				{
					++DeclarationOrder;
					continue;
				}

				const FName SanitizedKey = FInstancedPropertyBag::SanitizePropertyName(ParamName);
				if (Result.Contains(SanitizedKey))
				{
					++DeclarationOrder;
					continue;
				}

				const Audio::FParameterInterface::FInput* const* RegistryFound = RegistryByName.Find(ParamName);
				const Audio::FParameterInterface::FInput* RegistryInput = RegistryFound ? *RegistryFound : nullptr;

				const EPropertyBagPropertyType BagType = RegistryInput
					? ResolveInterfaceBagType(*RegistryInput)
					: MapAudioParamTypeToBagType(SoundParam.ParamType);
				if (BagType == EPropertyBagPropertyType::None)
				{
					++DeclarationOrder;
					continue;
				}

				Result.Add(SanitizedKey, BuildEntry(ParamName, SoundParam, RegistryInput, BagType, DeclarationOrder));
				++DeclarationOrder;
			}

			// Pass 3: interface-registered inputs the Sound's GetAllDefaultParameters didn't
			// surface. Rare in practice (would mean the Sound declares an interface
			// implementation whose runtime input map has gaps) but keeps interface
			// declarations authoritative when the runtime view is incomplete.
			for (const TPair<FName, const Audio::FParameterInterface::FInput*>& Pair : RegistryByName)
			{
				const FName ParamName = Pair.Key;
				const FName SanitizedKey = FInstancedPropertyBag::SanitizePropertyName(ParamName);
				if (Result.Contains(SanitizedKey))
				{
					continue;
				}
				const EPropertyBagPropertyType BagType = ResolveInterfaceBagType(*Pair.Value);
				if (BagType == EPropertyBagPropertyType::None)
				{
					continue;
				}
				Result.Add(SanitizedKey, BuildEntry(ParamName, Pair.Value->InitValue, Pair.Value, BagType, DeclarationOrder));
				++DeclarationOrder;
			}

			return Result;
		}
	} // namespace GeneratorSourceParameterStorePrivate

	bool FGeneratorSourceParameterStore::RemoveStaleParameters(const TMap<FName, FAvailableSourceParameter>& Available)
	{
		// Decide which added parameters survive and whether any metadata changed.
		// Both ParameterInfo and Available are keyed by the bag's sanitized property name,
		// so the survive/drop comparison is a direct sanitized-key lookup.
		TArray<FName> ToRemove;
		TMap<FName, FSourceParameterInfo> RefreshedInfo;
		RefreshedInfo.Reserve(ParameterInfo.Num());

#if WITH_EDITORONLY_DATA
		bool bMetadataChanged = false;
#endif // WITH_EDITORONLY_DATA

		for (const TPair<FName, FSourceParameterInfo>& Existing : ParameterInfo)
		{
			if (const FAvailableSourceParameter* Current = Available.Find(Existing.Key))
			{
				// Survives. Always carry the existing entry into the refreshed map so
				// non-editor builds preserve ParameterInfo correctly (the editor-only
				// metadata diff is layered on top in WITH_EDITORONLY_DATA configurations).
				FSourceParameterInfo Info = Existing.Value;
#if WITH_EDITORONLY_DATA
				if (Info.ParameterGroup != Current->Info.ParameterGroup
					|| Info.SortOrderIndex != Current->Info.SortOrderIndex
					|| !Info.DisplayName.EqualTo(Current->Info.DisplayName)
					|| !Info.Description.EqualTo(Current->Info.Description))
				{
					Info = Current->Info;
					bMetadataChanged = true;
				}
#endif // WITH_EDITORONLY_DATA
				RefreshedInfo.Add(Existing.Key, MoveTemp(Info));
			}
			else
			{
				ToRemove.Add(Existing.Key);
			}
		}

		if (ToRemove.IsEmpty()
#if WITH_EDITORONLY_DATA
			&& !bMetadataChanged
#endif // WITH_EDITORONLY_DATA
		)
		{
			return false;
		}

		// Prune the bag of removed entries. Values for surviving entries are left alone, which is
		// what preserves any user edits across Sound swaps. ToRemove already contains the
		// sanitized bag property names, so they pass through directly.
		if (!ToRemove.IsEmpty())
		{
			Parameters.RemovePropertiesByName(ToRemove);
		}

		ParameterInfo = MoveTemp(RefreshedInfo);
		return true;
	}

#if WITH_EDITOR
	TMap<FName, TArray<FAvailableSourceParameter>> FGeneratorSourceContext::GetAvailableParameters() const
	{
		using namespace GeneratorSourceParameterStorePrivate;

		TMap<FName, TArray<FAvailableSourceParameter>> Result;

		const TMap<FName, FAvailableSourceParameter> Available = CollectAvailableParameters(Sound);
		const TMap<FName, FSourceParameterInfo>& AlreadyAdded = SourceParameters.GetParameterInfo();

		for (const TPair<FName, FAvailableSourceParameter>& Pair : Available)
		{
			if (!AlreadyAdded.Contains(Pair.Key))
			{
				Result.FindOrAdd(Pair.Value.Info.ParameterGroup).Add(Pair.Value);
			}
		}

		for (TPair<FName, TArray<FAvailableSourceParameter>>& Pair : Result)
		{
			Pair.Value.Sort([](const FAvailableSourceParameter& Left, const FAvailableSourceParameter& Right)
			{
				return Left.Info.SortOrderIndex < Right.Info.SortOrderIndex;
			});
		}
		return Result;
	}

	bool FGeneratorSourceContext::RemoveStaleParameters()
	{
		using namespace GeneratorSourceParameterStorePrivate;

		const TMap<FName, FAvailableSourceParameter> Available = CollectAvailableParameters(Sound);
		return SourceParameters.RemoveStaleParameters(Available);
	}

	void FGeneratorSourceContext::RepopulateInterfaceParameterMetadata()
	{
		using namespace GeneratorSourceParameterStorePrivate;

		// ParameterName persists in serialized data, so this pass only refreshes the
		// editor-only metadata fields (DisplayName / Description / SortOrderIndex /
		// ParameterGroup) against the Sound's current interface surface.
		const TMap<FName, FAvailableSourceParameter> Available = CollectAvailableParameters(Sound);

		TMap<FName, FSourceParameterInfo> Refreshed = SourceParameters.GetParameterInfo();
		for (TPair<FName, FSourceParameterInfo>& Pair : Refreshed)
		{
			if (const FAvailableSourceParameter* Match = Available.Find(Pair.Key))
			{
				Pair.Value.ParameterGroup = Match->Info.ParameterGroup;
				Pair.Value.DisplayName = Match->Info.DisplayName;
				Pair.Value.Description = Match->Info.Description;
				Pair.Value.SortOrderIndex = Match->Info.SortOrderIndex;
			}
		}

		SourceParameters.SetParameterInfo(MoveTemp(Refreshed));
	}

	bool FGeneratorSourceContext::ResolveDefaultValue(FName ParamName, FAudioParameter& OutValue) const
	{
		using namespace GeneratorSourceParameterStorePrivate;

		if (ParamName.IsNone())
		{
			return false;
		}

		// 1. Sound asset's live defaults. For MetaSounds, GetAllDefaultParameters returns the
		// graph-input default literals - this lets a sibling MetaSound override the built-in
		// Default-group values (e.g. a "Volume" graph input set to -3 dB wins over the
		// signature's 0 dB).
		if (Sound)
		{
			TArray<FAudioParameter> SoundDefaults;
			if (Sound->GetAllDefaultParameters(SoundDefaults))
			{
				for (FAudioParameter& Param : SoundDefaults)
				{
					if (Param.ParamName == ParamName)
					{
						OutValue = MoveTemp(Param);
						return true;
					}
				}
			}

			// 2. Audio parameter interface registry fallback for interface inputs the Sound
			// doesn't surface via GetAllDefaultParameters.
			bool bFound = false;
			IterateSoundImplementedInputs(Sound, [&OutValue, &bFound, ParamName](FName, const Audio::FParameterInterface::FInput& Input)
			{
				if (!bFound && Input.InitValue.ParamName == ParamName)
				{
					OutValue = Input.InitValue;
					bFound = true;
				}
			});
			if (bFound)
			{
				return true;
			}
		}

		// 3. Built-in Default-group signature fallback. Reached when Sound is null, when Sound
		// is a wave (no graph inputs / no interfaces), or when a MetaSound doesn't expose a
		// matching input name.
		auto ParamMatchesName = [&OutValue, ParamName](const FAudioParameter& Param)
		{
			if (Param.ParamName == ParamName)
			{
				OutValue = Param;
				return true;
			}

			return false;
		};

		const TArray<FAudioParameter>& DefaultSignature = GetDefaultGeneratorSourceSignature();
		return DefaultSignature.ContainsByPredicate(ParamMatchesName);
	}

	const FSourceParameterInfo* FGeneratorSourceParameterStore::FindParameterInfo(FName SanitizedBagName) const
	{
		return ParameterInfo.Find(SanitizedBagName);
	}
#endif // WITH_EDITOR

	const FInstancedPropertyBag& FGeneratorSourceParameterStore::GetConstParameters() const
	{
		return Parameters;
	}

#if WITH_EDITOR
	bool FGeneratorSourceParameterStore::AddParameter(FName ParamName, const FSourceParameterInfo& Info, const FPropertyBagPropertyDesc& Desc, const FAudioParameter& DefaultValue)
	{
		using namespace GeneratorSourceParameterStorePrivate;

		if (ParamName.IsNone() || Desc.Name.IsNone() || Desc.ValueType == EPropertyBagPropertyType::None)
		{
			return false;
		}

		// ParameterInfo and the bag are both keyed by the descriptor's sanitized name.
		if (ParameterInfo.Contains(Desc.Name))
		{
			return false;
		}

		TArray<FPropertyBagPropertyDesc> SingleDesc;
		SingleDesc.Add(Desc);
		Parameters.AddProperties(SingleDesc);

		SetDefaultValue(Desc.Name, DefaultValue, Parameters);

		// Stamp ParameterName onto the stored info so the runtime path can recover the
		// Sound asset parameter name from a sanitized bag descriptor at any time.
		FSourceParameterInfo StoredInfo = Info;
		StoredInfo.ParameterName = ParamName;
		ParameterInfo.Add(Desc.Name, MoveTemp(StoredInfo));
		return true;
	}

	FInstancedPropertyBag& FGeneratorSourceParameterStore::GetParameters()
	{
		return Parameters;
	}

	FName FGeneratorSourceParameterStore::GetParametersPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(FGeneratorSourceParameterStore, Parameters);
	}

	bool FGeneratorSourceParameterStore::RemoveParameter(FName SanitizedBagName)
	{
		if (ParameterInfo.Contains(SanitizedBagName))
		{
			Parameters.RemovePropertyByName(SanitizedBagName);
			ParameterInfo.Remove(SanitizedBagName);
			return true;
		}

		return false;
	}
#endif // WITH_EDITOR

	const TMap<FName, FSourceParameterInfo>& FGeneratorSourceParameterStore::GetParameterInfo() const
	{
		return ParameterInfo;
	}

	bool FGeneratorSourceParameterStore::HasParameter(FName SanitizedBagName) const
	{
		const UPropertyBag* BagStruct = Parameters.GetPropertyBagStruct();
		return BagStruct != nullptr && BagStruct->FindPropertyDescByName(SanitizedBagName) != nullptr;
	}

	bool FGeneratorSourceParameterStore::IsEmpty() const
	{
		return Parameters.GetNumPropertiesInBag() == 0;
	}

	void FGeneratorSourceParameterStore::MergeInto(FGeneratorSourceParameterStore& OutStore) const
	{
		if (const UPropertyBag* BagStruct = Parameters.GetPropertyBagStruct())
		{
			if (const TConstArrayView<FPropertyBagPropertyDesc> Descs = BagStruct->GetPropertyDescs(); !Descs.IsEmpty())
			{
				OutStore.Parameters.AddProperties(Descs);
				OutStore.Parameters.CopyMatchingValuesByName(Parameters);

				OutStore.ParameterInfo.Append(ParameterInfo);
			}
		}
	}

	void FGeneratorSourceParameterStore::SetParameterInfo(TMap<FName, FSourceParameterInfo> NewInfo)
	{
		ParameterInfo = MoveTemp(NewInfo);
	}
} // namespace UE::Subsonic
