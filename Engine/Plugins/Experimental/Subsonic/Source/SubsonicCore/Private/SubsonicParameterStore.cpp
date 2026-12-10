// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicParameterStore.h"


namespace UE::Subsonic
{
	bool FSubsonicParameterStore::HasParameter(FName SanitizedBagName) const
	{
		return FindPropertyDescByName(SanitizedBagName) != nullptr;
	}

	void FSubsonicParameterStore::RemoveParameter(FName SanitizedBagName)
	{
		Parameters.RemovePropertyByName(SanitizedBagName);
	}

	void FSubsonicParameterStore::Reset()
	{
		Parameters = FInstancedPropertyBag { };
	}

	bool FSubsonicParameterStore::IsEmpty() const
	{
		bool bEmpty = Parameters.GetNumPropertiesInBag() == 0;
		return bEmpty;
	}

	void FSubsonicParameterStore::MergeFrom(const FSubsonicParameterStore& Other)
	{
		const UPropertyBag* OtherBagStruct = Other.Parameters.GetPropertyBagStruct();
		if (!OtherBagStruct)
		{
			return;
		}

		const TConstArrayView<FPropertyBagPropertyDesc> OtherDescs = OtherBagStruct->GetPropertyDescs();
		if (OtherDescs.IsEmpty())
		{
			return;
		}

		// Ensure all properties from Other exist in this bag, then overwrite the values.
		Parameters.AddProperties(OtherDescs);
		Parameters.CopyMatchingValuesByName(Other.Parameters);
	}

	const FPropertyBagPropertyDesc* FSubsonicParameterStore::FindPropertyDescByName(FName SanitizedBagName) const
	{
		if (const UPropertyBag* BagStruct = Parameters.GetPropertyBagStruct())
		{
			if (const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(SanitizedBagName))
			{
				return Desc;
			}
		}

		return nullptr;
	}

	const FInstancedPropertyBag& FSubsonicParameterStore::GetConstParameters() const
	{
		return Parameters;
	}

#if WITH_EDITORONLY_DATA
	FInstancedPropertyBag& FSubsonicParameterStore::GetParameters()
	{
		return Parameters;
	}

	FName FSubsonicParameterStore::GetParameterAccessPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(FSubsonicParameterStore, ParameterAccess);
	}

	FName FSubsonicParameterStore::GetParametersPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(FSubsonicParameterStore, Parameters);
	}

	ESubsonicParameterAccess FSubsonicParameterStore::GetParameterAccess(FName SanitizedBagName) const
	{
		const ESubsonicParameterAccess* FoundAccess = ParameterAccess.Find(SanitizedBagName);
		return FoundAccess != nullptr ? *FoundAccess : ESubsonicParameterAccess::Private;
	}

	void FSubsonicParameterStore::SetParameterAccess(FName SanitizedBagName, ESubsonicParameterAccess Access)
	{
		if (Parameters.FindPropertyDescByName(SanitizedBagName) == nullptr)
		{
			return;
		}

		// Keep the map lean: `Private` is the default when the name is absent,
		// so record only non-default access levels.
		if (Access == ESubsonicParameterAccess::Private)
		{
			ParameterAccess.Remove(SanitizedBagName);
		}
		else
		{
			ParameterAccess.Add(SanitizedBagName, Access);
		}
	}

	void FSubsonicParameterStore::ForEachParameter(TFunctionRef<void(const FPropertyBagPropertyDesc&, ESubsonicParameterAccess Access)> Func) const
	{
		if (const UPropertyBag* RuntimeStruct = Parameters.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : RuntimeStruct->GetPropertyDescs())
			{
				Func(Desc, GetParameterAccess(Desc.Name));
			}
		}
	}
#endif // WITH_EDITORONLY_DATA

	EPropertyBagResult FSubsonicParameterStore::SetValue(FName Name, const FProperty* SourceProperty, const void* SourceContainerAddress)
	{
		if (Name.IsNone() || SourceProperty == nullptr || SourceContainerAddress == nullptr)
		{
			return EPropertyBagResult::PropertyNotFound;
		}

		// AddProperty is a no-op when a matching property already exists (bOverwrite=true
		// still preserves existing values) and otherwise grows the bag's schema with the
		// incoming property's type. This lets callers treat the store as a "sparse
		// overlay" without having to pre-seed every slot.
		Parameters.AddProperty(Name, SourceProperty);

		// Dispatch by FProperty subclass and forward to the bag's strongly-typed SetValueX setters.
		if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(SourceProperty))
		{
			// FBoolProperty handles native-bool / bitfield variants internally;
			// always go through GetPropertyValue rather than reinterpreting the
			// raw byte.
			return Parameters.SetValueBool(Name, BoolProp->GetPropertyValue(SourceContainerAddress));
		}
		if (CastField<FByteProperty>(SourceProperty))
		{
			return Parameters.SetValueByte(Name, *static_cast<const uint8*>(SourceContainerAddress));
		}
		if (CastField<FIntProperty>(SourceProperty))
		{
			return Parameters.SetValueInt32(Name, *static_cast<const int32*>(SourceContainerAddress));
		}
		if (CastField<FInt64Property>(SourceProperty))
		{
			return Parameters.SetValueInt64(Name, *static_cast<const int64*>(SourceContainerAddress));
		}
		if (CastField<FFloatProperty>(SourceProperty))
		{
			return Parameters.SetValueFloat(Name, *static_cast<const float*>(SourceContainerAddress));
		}
		if (CastField<FDoubleProperty>(SourceProperty))
		{
			return Parameters.SetValueDouble(Name, *static_cast<const double*>(SourceContainerAddress));
		}
		if (CastField<FNameProperty>(SourceProperty))
		{
			return Parameters.SetValueName(Name, *static_cast<const FName*>(SourceContainerAddress));
		}
		if (CastField<FStrProperty>(SourceProperty))
		{
			return Parameters.SetValueString(Name, *static_cast<const FString*>(SourceContainerAddress));
		}
		if (const FObjectProperty* ObjectProp = CastField<FObjectProperty>(SourceProperty))
		{
			// Covers FObjectProperty and FClassProperty (the latter derives from
			// FObjectProperty). The bag's SetValueObject accepts UClass* through
			// UObject* implicit conversion when the slot type is Class.
			return Parameters.SetValueObject(Name, ObjectProp->GetObjectPropertyValue(SourceContainerAddress));
		}
		if (const FStructProperty* StructProp = CastField<FStructProperty>(SourceProperty))
		{
			return Parameters.SetValueStruct(Name, FConstStructView(StructProp->Struct, static_cast<const uint8*>(SourceContainerAddress)));
		}

		return EPropertyBagResult::TypeMismatch;
	}

	bool FSubsonicParameterStore::Serialize(FArchive& Ar)
	{
#if WITH_EDITORONLY_DATA
		if (Ar.IsSaving() && Ar.IsCooking())
		{
			// Clone *this onto the stack, prune any parameter from the clone whose
			// access is not Public, then run default tagged-property serialization
			// against the clone. The live `*this` is never mutated, so mid-call
			// invariants and any concurrent observer of editor state are unaffected.
			// FInstancedPropertyBag has value semantics (deep copy), so the clone's
			// bag mutation is independent of the source.
			FSubsonicParameterStore Cooked = *this;

			if (const UPropertyBag* BagStruct = Cooked.Parameters.GetPropertyBagStruct())
			{
				TArray<FName> PrivateNames;
				for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
				{
					if (GetParameterAccess(Desc.Name) != ESubsonicParameterAccess::Public)
					{
						PrivateNames.Add(Desc.Name);
					}
				}
				if (!PrivateNames.IsEmpty())
				{
					Cooked.Parameters.RemovePropertiesByName(PrivateNames);
				}
			}

			UScriptStruct* Struct = StaticStruct();
			Struct->SerializeTaggedProperties(Ar, reinterpret_cast<uint8*>(&Cooked), Struct, nullptr);
			return true;
		}
#endif
		// Non-cook archives (in-editor saves, loads of any kind, transient, duplicate)
		// fall back to default tagged-property serialization.
		return false;
	}
} // namespace UE::Subsonic
