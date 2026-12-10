// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFWireSafety.h"

#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/StrProperty.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace UE::MTF
{
	namespace Private
	{
		static bool ValidatePropertyWireSafety(const FProperty* Property, const FString& PropertyPath, TSet<const UScriptStruct*>& VisitedStructs, FString& OutError)
		{
			if (Property->IsA<FNumericProperty>() ||
				Property->IsA<FStrProperty>() ||
				Property->IsA<FNameProperty>() ||
				Property->IsA<FTextProperty>() ||
				Property->IsA<FBoolProperty>() ||
				Property->IsA<FEnumProperty>() ||
				Property->IsA<FByteProperty>() ||
				Property->IsA<FSoftObjectProperty>() ||
				Property->IsA<FSoftClassProperty>() ||
				Property->IsA<FClassProperty>())
			{
				return true;
			}

			if (Property->IsA<FObjectProperty>() ||
				Property->IsA<FWeakObjectProperty>() ||
				Property->IsA<FLazyObjectProperty>())
			{
				OutError = FString::Printf(TEXT("%ls is %ls: raw UObject ref is not wire-safe (use FActorHandle, FMTFObjectHandle, FSoftObjectPath, or FSoftClassPath)"), *PropertyPath, *Property->GetClass()->GetName());
				return false;
			}

			if (Property->IsA<FInterfaceProperty>())
			{
				OutError = FString::Printf(TEXT("%ls is FInterfaceProperty (TScriptInterface): holds raw UObject*, not wire-safe"), *PropertyPath);
				return false;
			}

			if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
			{
				return ValidatePropertyWireSafety(ArrayProp->Inner, PropertyPath + TEXT(" (array element)"), VisitedStructs, OutError);
			}

			if (const FMapProperty* MapProp = CastField<FMapProperty>(Property))
			{
				return ValidatePropertyWireSafety(MapProp->KeyProp, PropertyPath + TEXT(" (map key)"), VisitedStructs, OutError) &&
					   ValidatePropertyWireSafety(MapProp->ValueProp, PropertyPath + TEXT(" (map value)"), VisitedStructs, OutError);
			}

			if (const FSetProperty* SetProp = CastField<FSetProperty>(Property))
			{
				return ValidatePropertyWireSafety(SetProp->ElementProp, PropertyPath + TEXT(" (set element)"), VisitedStructs, OutError);
			}

			if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
			{
				if (StructProp->Struct == nullptr)
				{
					return true;
				}

				// STRUCT_SerializeNative authors own their own wire layout; the property graph isn't authoritative.
				if ((StructProp->Struct->StructFlags & STRUCT_SerializeNative) != 0)
				{
					return true;
				}

				if (VisitedStructs.Contains(StructProp->Struct))
				{
					return true;
				}
				VisitedStructs.Add(StructProp->Struct);

				for (TFieldIterator<FProperty> FieldIt(StructProp->Struct); FieldIt; ++FieldIt)
				{
					const FProperty* ChildProperty = *FieldIt;
					if (!ValidatePropertyWireSafety(ChildProperty, PropertyPath + TEXT(".") + ChildProperty->GetName(), VisitedStructs, OutError))
					{
						return false;
					}
				}
				return true;
			}

			OutError = FString::Printf(TEXT("%ls is %ls: property class not in wire-safe allowlist"), *PropertyPath, *Property->GetClass()->GetName());
			return false;
		}
	}

	bool ValidateStructFieldsWireSafe(const UScriptStruct* Struct, FString& OutFailPath)
	{
		if (Struct == nullptr)
		{
			return true;
		}

		if ((Struct->StructFlags & STRUCT_SerializeNative) != 0)
		{
			return true;
		}

		TSet<const UScriptStruct*> VisitedStructs;
		VisitedStructs.Add(Struct);

		for (TFieldIterator<FProperty> PropertyIt(Struct); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;

			FString FieldError;
			if (!Private::ValidatePropertyWireSafety(Property, Property->GetName(), VisitedStructs, FieldError))
			{
				OutFailPath = FString::Printf(TEXT("%s.%s"), *Struct->GetName(), *FieldError);
				return false;
			}
		}

		return true;
	}

	bool ValidateUFunctionWireSafety(UFunction* Function, FString& OutError)
	{
		TSet<const UScriptStruct*> VisitedStructs;

		for (TFieldIterator<FProperty> ParamIt(Function); ParamIt; ++ParamIt)
		{
			const FProperty* Property = *ParamIt;
			if (!Property->HasAllPropertyFlags(CPF_Parm))
			{
				continue;
			}

			// const T& inputs carry CPF_OutParm too; only mutable (UPARAM(ref) / T&) refs are true out-params.
			if (Property->HasAnyPropertyFlags(CPF_OutParm) && !Property->HasAnyPropertyFlags(CPF_ReturnParm | CPF_ConstParm))
			{
				OutError = FString::Printf(TEXT("%ls is an out-param: currently supports return value only (rewrap as USTRUCT return)"), *Property->GetName());
				return false;
			}

			if (!Private::ValidatePropertyWireSafety(Property, Property->GetName(), VisitedStructs, OutError))
			{
				return false;
			}
		}

		return true;
	}
}
