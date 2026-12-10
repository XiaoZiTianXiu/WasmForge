// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslPropertyCodec.h"

#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslNumberText.h"
#include "GraphDsl/DslValueForms.h"

#include "Internationalization/TextPackageNamespaceUtil.h"
#include "Misc/AsciiSet.h"
#include "Misc/PackageName.h"
#include "Misc/StringOutputDevice.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/Field.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrProperty.h"
#include "UObject/StructOnScope.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::Props
{
	using UE::GraphDsl::FDslForm;
	using UE::GraphDsl::EDslFormKind;

	namespace
	{
		// Vector-family structs have canonical tuple order; Rotator and Transform do not.
		struct FVectorFamily
		{
			UScriptStruct* (*Get)();
			TArray<FName> Components;
		};
		TConstArrayView<FVectorFamily> VectorFamilies()
		{
			static const FVectorFamily Families[] = {
				{ &TBaseStructure<FVector>::Get, { TEXT("X"), TEXT("Y"), TEXT("Z") } },
				{ &TBaseStructure<FVector2D>::Get, { TEXT("X"), TEXT("Y") } },
				{ &TBaseStructure<FVector4>::Get, { TEXT("X"), TEXT("Y"), TEXT("Z"), TEXT("W") } },
				{ &TBaseStructure<FQuat>::Get, { TEXT("X"), TEXT("Y"), TEXT("Z"), TEXT("W") } },
			};
			return Families;
		}

		bool GetVectorComponents(const UScriptStruct* Struct, TArray<FName>& OutComponents)
		{
			for (const FVectorFamily& Family : VectorFamilies())
			{
				if (Struct && Struct == Family.Get())
				{
					OutComponents = Family.Components;
					return true;
				}
			}
			return false;
		}

		bool WriteNumeric(const FNumericProperty* Numeric, void* ValuePtr, const FDslForm& Value, FString& OutError)
		{
			if (Numeric->IsFloatingPoint())
			{
				double D = 0.0;
				if (Value.Kind == EDslFormKind::Float) { D = Value.FloatValue; }
				else if (Value.Kind == EDslFormKind::Int) { D = static_cast<double>(Value.IntValue); }
				else { OutError = TEXT("expected a number"); return false; }
				Numeric->SetFloatingPointPropertyValue(ValuePtr, D);
				return true;
			}
			int64 I = 0;
			if (Value.Kind == EDslFormKind::Int) { I = Value.IntValue; }
			else if (Value.Kind == EDslFormKind::Float) { I = static_cast<int64>(Value.FloatValue); }
			else if (Value.Kind == EDslFormKind::Bool) { I = Value.bBoolValue ? 1 : 0; }
			else { OutError = TEXT("expected an integer"); return false; }
			// Range-check scratch storage because SetIntPropertyValue silently narrows out-of-range values.
			{
				void* Scratch = FMemory::Malloc(Numeric->GetSize(), Numeric->GetMinAlignment());
				Numeric->InitializeValue(Scratch);
				Numeric->SetIntPropertyValue(Scratch, I);
				const FString ReadBack = Numeric->GetNumericPropertyValueToString(Scratch);
				Numeric->DestroyValue(Scratch);
				FMemory::Free(Scratch);
				if (ReadBack != LexToString(I))
				{
					OutError = FString::Printf(TEXT("%lld is out of range for %s"), I, *Numeric->GetCPPType());
					return false;
				}
			}
			Numeric->SetIntPropertyValue(ValuePtr, I);
			return true;
		}

		FDslForm ReadNumeric(const FNumericProperty* Numeric, const void* ValuePtr)
		{
			if (CastField<FFloatProperty>(Numeric))
			{
				// Preserve the stored float32 value without exposing noise from promotion to double.
				return FDslForm::MakeFloat(CanonicalFloat(static_cast<float>(Numeric->GetFloatingPointPropertyValue(ValuePtr))));
			}
			if (Numeric->IsFloatingPoint())
			{
				return FDslForm::MakeFloat(Numeric->GetFloatingPointPropertyValue(ValuePtr));
			}
			return FDslForm::MakeInt(Numeric->GetSignedIntPropertyValue(ValuePtr));
		}

		// Accept short, qualified, and unnamed numeric enum values.
		bool ResolveEnumValue(const UEnum* Enum, const FDslForm& Value, int64& OutValue, FString& OutError)
		{
			// Numeric forms preserve unnamed underlying enum values.
			if (Value.Kind == EDslFormKind::Int)
			{
				OutValue = Value.IntValue;
				return true;
			}
			FString Text;
			if (!Forms::TryValueText(Value, Text))
			{
				OutError = TEXT("expected an enum entry name");
				return false;
			}
			if (Value.Kind == EDslFormKind::Symbol && Text.IsNumeric())
			{
				OutValue = FCString::Atoi64(*Text);
				return true;
			}
			int64 Found = Enum->GetValueByNameString(Text);
			if (Found == INDEX_NONE && !Text.Contains(TEXT("::")))
			{
				Found = Enum->GetValueByNameString(Enum->GenerateFullEnumName(*Text));
			}
			if (Found == INDEX_NONE)
			{
				OutError = FString::Printf(TEXT("'%s' is not a value of enum %s"), *Text, *Enum->GetName());
				return false;
			}
			OutValue = Found;
			return true;
		}

		FDslForm ReadEnumName(const UEnum* Enum, int64 EnumValue)
		{
			const int32 Index = Enum->GetIndexByValue(EnumValue);
			if (Index == INDEX_NONE)
			{
				// A value outside the enum has no entry name and carries its number instead.
				return FDslForm::MakeInt(EnumValue);
			}
			return Values::BareOrString(Enum->GetNameStringByIndex(Index));
		}

		// Building a name of NAME_SIZE characters or more is fatal. This limits the whole path, for a destination that resolves or
		// loads it: ResolveName2 can make one name of everything after the package (e.g. /Game/P.A:Sub.Sub when A is not loaded).
		bool CheckPathFits(const FString& Path, FString& OutError)
		{
			if (Path.Len() < NAME_SIZE)
			{
				return true;
			}
			OutError = FString::Printf(TEXT("'%s...' is %d characters long; a path can hold at most %d"), *Path.Left(40), Path.Len(), NAME_SIZE - 1);
			return false;
		}

		// FSoftObjectPath::SetPath splits a path at the first two '.' or ':' delimiters into a package name and an asset name,
		// and keeps the rest as a string, so only those two names are limited. The split mirrors SetPath.
		bool CheckSoftPathNamesFit(const FString& Path, FString& OutError)
		{
			constexpr FAsciiSet Delimiters = FAsciiSet(".") + (char)SUBOBJECT_DELIMITER_CHAR;
			const FStringView ObjectPath = FPackageName::ExportTextPathToObjectPath(FStringView(Path));
			const FStringView PackageName = FAsciiSet::FindPrefixWithout(ObjectPath, Delimiters);
			const FStringView AssetName = FAsciiSet::FindPrefixWithout(ObjectPath.RightChop(PackageName.Len() + 1), Delimiters);
			for (const FStringView Name : { PackageName, AssetName })
			{
				if (Name.Len() >= NAME_SIZE)
				{
					OutError = FString::Printf(TEXT("'%s...' in path '%s...' is %d characters long; a name can hold at most %d"),
						*FString(Name.Left(40)), *Path.Left(40), Name.Len(), NAME_SIZE - 1);
					return false;
				}
			}
			return true;
		}

		bool WriteObjectRef(const FObjectPropertyBase* ObjProp, void* ValuePtr, const FDslForm& Value, FString& OutError)
		{
			FString Text;
			if (!Forms::TryValueText(Value, Text))
			{
				OutError = TEXT("expected an object reference");
				return false;
			}
			FString Path;
			if (!Values::StripRefPrefix(Text, Path))
			{
				Path = Text; // a bare quoted path is accepted (the target type disambiguates)
			}
			if (Path.IsEmpty() || Path == TEXT("null") || Path == TEXT("None"))
			{
				ObjProp->SetObjectPropertyValue(ValuePtr, nullptr);
				return true;
			}

			// A soft reference (a soft class property is one too) only stores the path; every other destination resolves or loads it.
			const bool bSoftReference = ObjProp->IsA<FSoftObjectProperty>();
			if (bSoftReference ? !CheckSoftPathNamesFit(Path, OutError) : !CheckPathFits(Path, OutError))
			{
				return false;
			}

			if (const FClassProperty* ClassProp = CastField<FClassProperty>(ObjProp))
			{
				UClass* Resolved = FSoftClassPath(Path).ResolveClass();
				if (!Resolved) { Resolved = LoadClass<UObject>(nullptr, *Path); }
				if (!Resolved)
				{
					OutError = FString::Printf(TEXT("could not resolve class '%s'"), *Path);
					return false;
				}
				ClassProp->SetObjectPropertyValue(ValuePtr, Resolved);
				return true;
			}
			if (const FSoftClassProperty* SoftClassProp = CastField<FSoftClassProperty>(ObjProp))
			{
				SoftClassProp->SetPropertyValue(ValuePtr, FSoftObjectPtr(FSoftObjectPath(Path)));
				return true;
			}
			if (const FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(ObjProp))
			{
				SoftObjProp->SetPropertyValue(ValuePtr, FSoftObjectPtr(FSoftObjectPath(Path)));
				return true;
			}

			UObject* Resolved = StaticLoadObject(ObjProp->PropertyClass, nullptr, *Path);
			if (!Resolved)
			{
				OutError = FString::Printf(TEXT("could not load object '%s'"), *Path);
				return false;
			}
			ObjProp->SetObjectPropertyValue(ValuePtr, Resolved);
			return true;
		}

		FDslForm ReadObjectRef(const FObjectPropertyBase* ObjProp, const void* ValuePtr)
		{
			// Property type disambiguates bare paths; prefixed paths remain accepted on write.
			FString Path;
			if (const FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(ObjProp))
			{
				Path = SoftObjProp->GetPropertyValue(ValuePtr).ToSoftObjectPath().ToString();
			}
			else if (const FSoftClassProperty* SoftClassProp = CastField<FSoftClassProperty>(ObjProp))
			{
				Path = SoftClassProp->GetPropertyValue(ValuePtr).ToSoftObjectPath().ToString();
			}
			else if (const UObject* Referenced = ObjProp->GetObjectPropertyValue(ValuePtr))
			{
				Path = Referenced->GetPathName();
			}
			if (Path.IsEmpty())
			{
				return FDslForm::MakeSymbol(TEXT("null"));
			}
			return Values::BareOrString(Path);
		}

		// Instanced subobjects need an owner for their outer and matching class selector.
		bool WriteValueIntoProperty(UObject* Owner, FProperty* Property, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks);
		EReadResult ReadValueFromProperty(const FProperty* Property, const void* ValuePtr, const void* DefaultValuePtr, FDslForm& OutForm, FString& OutError, const FDslPropertyCodecHooks* Hooks);

		bool WriteVectorTuple(const UScriptStruct* Struct, void* StructPtr, const TArray<FName>& Components, const FDslForm& Value, FString& OutError)
		{
			if (Value.Kind != EDslFormKind::List || Value.Items.Num() != Components.Num())
			{
				OutError = FString::Printf(TEXT("expected a %d-component tuple for %s"), Components.Num(), *Struct->GetName());
				return false;
			}
			for (int32 i = 0; i < Components.Num(); ++i)
			{
				FProperty* Comp = Struct->FindPropertyByName(Components[i]);
				const FNumericProperty* Numeric = CastField<FNumericProperty>(Comp);
				if (!Numeric)
				{
					OutError = FString::Printf(TEXT("%s has no numeric component %s"), *Struct->GetName(), *Components[i].ToString());
					return false;
				}
				if (!WriteNumeric(Numeric, Numeric->ContainerPtrToValuePtr<void>(StructPtr), Value.Items[i], OutError))
				{
					return false;
				}
			}
			return true;
		}

		/** Resolves a field by the authored name emitted to DSL. Native fields usually use their
		 * internal name, while user-defined and Verse types may expose a friendlier authored name. */
		FProperty* FindFieldByReadName(const UStruct* Struct, const FString& Name)
		{
			if (FProperty* ByName = Struct->FindPropertyByName(Names::FindExistingName(Name)))
			{
				return ByName;
			}
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				if (It->GetAuthoredName() == Name)
				{
					return *It;
				}
			}
			return nullptr;
		}

		bool IsNativeOutput(const FProperty& Param)
		{
			return Param.HasAnyPropertyFlags(CPF_OutParm) && !Param.HasAnyPropertyFlags(CPF_ConstParm | CPF_ReturnParm);
		}

		// Make's return value, or Break's struct input: the first parameter that is neither an output nor a return.
		const FProperty* StructParam(UFunction* Function, bool bReturn)
		{
			for (TFieldIterator<FProperty> It(Function); It; ++It)
			{
				if (bReturn ? It->HasAnyPropertyFlags(CPF_ReturnParm) : !IsNativeOutput(**It) && !It->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					return *It;
				}
			}
			return nullptr;
		}

		bool IsStructParam(UFunction* Function, bool bReturn, const UScriptStruct* Struct)
		{
			const FStructProperty* Param = Function ? CastField<FStructProperty>(StructParam(Function, bReturn)) : nullptr;
			return Param && Param->Struct == Struct;
		}

		/** A pair whose Break exposes no members, or whose Make takes the struct itself (GameplayTag's
		 *  GetTagName/MakeLiteralGameplayTag), would read every value as empty and write it as the default. */
		bool CanCarryValue(UFunction* Make, UFunction* Break, const UScriptStruct* Struct)
		{
			for (TFieldIterator<FProperty> It(Make); It; ++It)
			{
				const FStructProperty* Param = CastField<FStructProperty>(*It);
				if (Param && Param->Struct == Struct && !Param->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					return false;
				}
			}
			for (TFieldIterator<FProperty> It(Break); It; ++It)
			{
				if (IsNativeOutput(**It))
				{
					return true;
				}
			}
			return false;
		}

		/** Native Make/Break parameters are Blueprint-facing member names (for example, Transform's
		 *  Location rather than Translation) and match split pins. */
		bool NativeMakeBreak(const UScriptStruct* Struct, const FDslPropertyCodecHooks* Hooks, UFunction*& OutMake, UFunction*& OutBreak)
		{
			if (!Hooks || !Hooks->bNativeMakeBreak)
			{
				return false;
			}
			OutMake = FindObject<UFunction>(nullptr, *Struct->GetMetaData(TEXT("HasNativeMake")));
			OutBreak = FindObject<UFunction>(nullptr, *Struct->GetMetaData(TEXT("HasNativeBreak")));
			return IsStructParam(OutMake, true, Struct) && IsStructParam(OutBreak, false, Struct)
				&& CanCarryValue(OutMake, OutBreak, Struct);
		}

		// Static library functions run on their class default object.
		void CallNative(UFunction* Function, void* Params)
		{
			Function->GetOuterUClass()->GetDefaultObject()->ProcessEvent(Function, Params);
		}

		// Runs the Break function on Value; its output parameters are the struct's members.
		void BreakValue(const UScriptStruct* Struct, UFunction* Break, const void* Value, FStructOnScope& OutParams)
		{
			Struct->CopyScriptStruct(StructParam(Break, false)->ContainerPtrToValuePtr<void>(OutParams.GetStructMemory()), Value);
			CallNative(Break, OutParams.GetStructMemory());
		}

		// Seed Make parameters from the constructed default, then overlay the authored members.
		bool WriteNativeMake(UObject* Owner, const UScriptStruct* Struct, UFunction* Make, UFunction* Break, void* StructPtr,
			const TArray<TPair<FString, const FDslForm*>>& Pairs, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			FStructScratch DefaultValue(*Struct);
			FStructOnScope Default(Break);
			BreakValue(Struct, Break, DefaultValue.Get(), Default);
			FStructOnScope Params(Make);
			uint8* Memory = Params.GetStructMemory();
			TSet<FString> Used;
			for (TFieldIterator<FProperty> It(Make); It; ++It)
			{
				FProperty* Param = *It;
				if (Param->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					continue;
				}
				void* ValuePtr = Param->ContainerPtrToValuePtr<void>(Memory);
				const TPair<FString, const FDslForm*>* Pair = Pairs.FindByPredicate(
					[Param](const TPair<FString, const FDslForm*>& Candidate) { return Candidate.Key == Param->GetName(); });
				if (Pair)
				{
					Used.Add(Pair->Key);
					if (!WriteValueIntoProperty(Owner, Param, ValuePtr, *Pair->Value, OutError, Hooks))
					{
						return false;
					}
					continue;
				}
				const FProperty* Member = Break->FindPropertyByName(Param->GetFName());
				if (Member && IsNativeOutput(*Member) && Member->SameType(Param))
				{
					Param->CopyCompleteValue(ValuePtr, Member->ContainerPtrToValuePtr<void>(Default.GetStructMemory()));
				}
			}
			for (const TPair<FString, const FDslForm*>& Pair : Pairs)
			{
				if (!Used.Contains(Pair.Key))
				{
					OutError = FString::Printf(TEXT("%s has no member '%s'"), *Struct->GetName(), *Pair.Key);
					return false;
				}
			}
			CallNative(Make, Memory);
			Struct->CopyScriptStruct(StructPtr, StructParam(Make, true)->ContainerPtrToValuePtr<void>(Memory));
			return true;
		}

		bool WriteStructFields(UObject* Owner, const UScriptStruct* Struct, void* StructPtr,
			const TArray<TPair<FString, const FDslForm*>>& Pairs, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			for (const TPair<FString, const FDslForm*>& Pair : Pairs)
			{
				if (Pair.Key.Len() >= NAME_SIZE)
				{
					OutError = FString::Printf(TEXT("field '%s...' is %d characters long; a name can hold at most %d"), *Pair.Key.Left(40), Pair.Key.Len(), NAME_SIZE - 1);
					return false;
				}
				FProperty* Field = FindFieldByReadName(Struct, Pair.Key);
				if (!Field)
				{
					OutError = FString::Printf(TEXT("%s has no field '%s'"), *Struct->GetName(), *Pair.Key);
					return false;
				}
				if (!WriteValueIntoProperty(Owner, Field, Field->ContainerPtrToValuePtr<void>(StructPtr), *Pair.Value, OutError, Hooks))
				{
					return false;
				}
			}
			return true;
		}

		// Breaks the live value and the constructed default; members that agree are omitted.
		EReadResult ReadNativeBreak(const UScriptStruct* Struct, UFunction* Break, const void* StructPtr, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			FStructScratch DefaultValue(*Struct);
			FStructOnScope Live(Break);
			FStructOnScope Default(Break);
			BreakValue(Struct, Break, StructPtr, Live);
			BreakValue(Struct, Break, DefaultValue.Get(), Default);
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(TEXT("struct")));
			for (TFieldIterator<FProperty> It(Break); It; ++It)
			{
				FProperty* Param = *It;
				if (!IsNativeOutput(*Param))
				{
					continue;
				}
				FString Ignored;
				FDslForm MemberForm;
				const EReadResult Result = ReadValueFromProperty(Param, Param->ContainerPtrToValuePtr<void>(Live.GetStructMemory()),
					Param->ContainerPtrToValuePtr<void>(Default.GetStructMemory()), MemberForm, Ignored, Hooks);
				if (Result == EReadResult::Unsupported)
				{
					return EReadResult::Unsupported;
				}
				if (Result == EReadResult::Value)
				{
					Items.Add(FDslForm::MakeExternalName(FString(TEXT(":")) + Param->GetName()));
					Items.Add(MoveTemp(MemberForm));
				}
			}
			OutForm = FDslForm::MakeList(MoveTemp(Items));
			return EReadResult::Value;
		}

		bool WriteGenericStruct(UObject* Owner, const UScriptStruct* Struct, void* StructPtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			if (Value.Kind != EDslFormKind::List)
			{
				return false;
			}
			TArray<TPair<FString, const FDslForm*>> Pairs;
			if (!Values::ParseStructPairs(Value, Pairs))
			{
				OutError = FString::Printf(TEXT("malformed (struct ...) for %s"), *Struct->GetName());
				return false;
			}
			UFunction* Make = nullptr;
			UFunction* Break = nullptr;
			if (NativeMakeBreak(Struct, Hooks, Make, Break))
			{
				return WriteNativeMake(Owner, Struct, Make, Break, StructPtr, Pairs, OutError, Hooks);
			}
			// Reinitialize to the defaults reads compare against: identity Transform, or a user-defined struct's default values.
			Struct->DestroyStruct(StructPtr);
			Struct->InitializeStruct(StructPtr);
			return WriteStructFields(Owner, Struct, StructPtr, Pairs, OutError, Hooks);
		}

		FDslForm ReadVectorTuple(const UScriptStruct* Struct, const void* StructPtr, const TArray<FName>& Components)
		{
			TArray<FDslForm> Items;
			for (const FName& Comp : Components)
			{
				const FNumericProperty* Numeric = CastField<FNumericProperty>(Struct->FindPropertyByName(Comp));
				Items.Add(Numeric ? ReadNumeric(Numeric, Numeric->ContainerPtrToValuePtr<void>(StructPtr)) : FDslForm::MakeInt(0));
			}
			return FDslForm::MakeList(MoveTemp(Items));
		}

		/** Reads the struct's fields after Head, rejecting the whole struct when any field is
		 * unrepresentable, or when it has no fields to carry a value that differs from the default. */
		EReadResult ReadStructFields(const UScriptStruct* Struct, const void* StructPtr, FDslForm Head, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			// Compare fields against constructor defaults, not zeroed memory.
			FStructScratch DefaultStorage(*Struct);

			TArray<FDslForm> Items;
			Items.Add(MoveTemp(Head));
			bool bUnsupported = false;
			bool bHasFields = false;
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				FProperty* Field = *It;
				if (Field->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated))
				{
					// Skip transient display state that would churn the text.
					continue;
				}
				bHasFields = true;
				const void* FieldPtr = Field->ContainerPtrToValuePtr<void>(StructPtr);
				const void* DefaultFieldPtr = Field->ContainerPtrToValuePtr<void>(DefaultStorage.Get());
				FString Ignored;
				FDslForm FieldForm;
				const EReadResult Result = ReadValueFromProperty(Field, FieldPtr, DefaultFieldPtr, FieldForm, Ignored, Hooks);
				if (Result == EReadResult::AtDefault)
				{
					continue; // Omit fields that match their constructed defaults.
				}
				if (Result == EReadResult::Unsupported)
				{
					bUnsupported = true; // Reject the containing struct as well.
					break;
				}
				Items.Add(FDslForm::MakeExternalName(FString(TEXT(":")) + Field->GetAuthoredName()));
				Items.Add(MoveTemp(FieldForm));
			}
			if (bUnsupported || (!bHasFields && !Struct->CompareScriptStruct(StructPtr, DefaultStorage.Get(), PPF_None)))
			{
				return EReadResult::Unsupported;
			}
			OutForm = FDslForm::MakeList(MoveTemp(Items));
			return EReadResult::Value;
		}

		EReadResult ReadGenericStruct(const UScriptStruct* Struct, const void* StructPtr, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			UFunction* Make = nullptr;
			UFunction* Break = nullptr;
			if (NativeMakeBreak(Struct, Hooks, Make, Break))
			{
				return ReadNativeBreak(Struct, Break, StructPtr, OutForm, Hooks);
			}
			return ReadStructFields(Struct, StructPtr, FDslForm::MakeSymbol(TEXT("struct")), OutForm, Hooks);
		}

		// The head names the held type, so the value reads and writes as its own fields.
		EReadResult ReadInstancedStruct(const FInstancedStruct& Instanced, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			const UScriptStruct* Struct = Instanced.GetScriptStruct();
			if (!Struct)
			{
				OutForm = FDslForm::MakeSymbol(TEXT("null"));
				return EReadResult::Value;
			}
			// Generated types, such as property bags, have no path a write could load.
			if (Struct->GetPackage() == GetTransientPackage())
			{
				return EReadResult::Unsupported;
			}
			return ReadStructFields(Struct, Instanced.GetMemory(),
				FDslForm::MakeSymbol(FString(Values::StructPrefix) + Struct->GetPathName()), OutForm, Hooks);
		}

		// A TInstancedStruct<T> property, or the container holding it, names T as its BaseStruct.
		const UScriptStruct* InstancedBaseStruct(const FProperty* OwnerProperty)
		{
			for (const FProperty* Property = OwnerProperty; Property; Property = Property->GetOwner<FProperty>())
			{
				if (Property->HasMetaData(TEXT("BaseStruct")))
				{
					return FindObject<UScriptStruct>(nullptr, *Property->GetMetaData(TEXT("BaseStruct")));
				}
			}
			return nullptr;
		}

		bool WriteInstancedStruct(UObject* Owner, const FProperty* OwnerProperty, FInstancedStruct& Instanced, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			FString Head;
			if (Forms::TryValueText(Value, Head) && Head == TEXT("null"))
			{
				Instanced.Reset();
				return true;
			}
			TArray<TPair<FString, const FDslForm*>> Pairs;
			if (Value.Kind != EDslFormKind::List || Value.Items.IsEmpty() || !Forms::TryValueText(Value.Items[0], Head)
				|| !Head.StartsWith(Values::StructPrefix, ESearchCase::CaseSensitive) || !Values::ParseKeywordPairs(Value, 1, Pairs))
			{
				OutError = TEXT("expected (struct:/path :Field value ...) or null for an instanced struct");
				return false;
			}
			const FString Path = Head.RightChop(FCString::Strlen(Values::StructPrefix));
			if (!CheckPathFits(Path, OutError))
			{
				return false;
			}
			const UScriptStruct* Struct = LoadObject<UScriptStruct>(nullptr, *Path);
			if (!Struct)
			{
				OutError = FString::Printf(TEXT("could not resolve struct '%s'"), *Path);
				return false;
			}
			const UScriptStruct* Base = InstancedBaseStruct(OwnerProperty);
			if (Base && !Struct->IsChildOf(Base))
			{
				OutError = FString::Printf(TEXT("'%s' is not a %s"), *Path, *Base->GetName());
				return false;
			}
			Instanced.InitializeAs(Struct);
			return WriteStructFields(Owner, Struct, Instanced.GetMutableMemory(), Pairs, OutError, Hooks);
		}

		// OwnerProperty supplies hook metadata; it is null for a bare struct value.
		bool WriteStruct(UObject* Owner, const UScriptStruct* Struct, const FProperty* OwnerProperty, void* StructPtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			if (Hooks && Hooks->TryWriteStruct)
			{
				const EDslHookVerdict Verdict = Hooks->TryWriteStruct(Struct, OwnerProperty, StructPtr, Value, OutError);
				if (Verdict != EDslHookVerdict::NotHandled)
				{
					return Verdict == EDslHookVerdict::Handled;
				}
			}

			// A domain hook completely owns the form syntax of each struct type it claims.
			if (Hooks && Hooks->IsCustomStruct && Hooks->IsCustomStruct(Struct))
			{
				return Hooks->WriteCustomStruct(Struct, StructPtr, Value, OutError);
			}

			// Build in scratch so a failing field never leaves the live struct half-written.
			FStructScratch Scratch(*Struct);
			// Text import may set only the fields it mentions, so start from the live value.
			Struct->CopyScriptStruct(Scratch.Get(), StructPtr);

			bool bWritten = false;
			if (Struct == FInstancedStruct::StaticStruct())
			{
				bWritten = WriteInstancedStruct(Owner, OwnerProperty, *static_cast<FInstancedStruct*>(Scratch.Get()), Value, OutError, Hooks);
			}
			// Explicit struct forms override positional vector syntax.
			else if (Values::IsStructForm(Value))
			{
				bWritten = WriteGenericStruct(Owner, Struct, Scratch.Get(), Value, OutError, Hooks);
			}
			else
			{
				TArray<FName> Components;
				if (GetVectorComponents(Struct, Components) && Value.Kind == EDslFormKind::List)
				{
					bWritten = WriteVectorTuple(Struct, Scratch.Get(), Components, Value, OutError);
				}
				else
				{
					FString Text;
					if (Forms::TryValueText(Value, Text))
					{
						FStringOutputDevice Errors;
						bWritten = Struct->ImportText(*Text, Scratch.Get(), nullptr, PPF_None, &Errors, Struct->GetName()) != nullptr;
					}
					if (!bWritten)
					{
						OutError = FString::Printf(TEXT("cannot write value into struct %s"), *Struct->GetName());
					}
				}
			}
			if (bWritten)
			{
				Struct->CopyScriptStruct(StructPtr, Scratch.Get());
			}
			return bWritten;
		}

		EReadResult ReadStruct(const UScriptStruct* Struct, const FProperty* OwnerProperty, const void* StructPtr, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			if (Hooks && Hooks->TryReadStruct)
			{
				const EDslHookVerdict Verdict = Hooks->TryReadStruct(Struct, OwnerProperty, StructPtr, OutForm);
				if (Verdict != EDslHookVerdict::NotHandled)
				{
					return Verdict == EDslHookVerdict::Handled ? EReadResult::Value : EReadResult::Unsupported;
				}
			}
			if (Hooks && Hooks->IsCustomStruct && Hooks->IsCustomStruct(Struct))
			{
				return Hooks->ReadCustomStruct(Struct, StructPtr, OutForm);
			}
			if (Struct == FInstancedStruct::StaticStruct())
			{
				return ReadInstancedStruct(*static_cast<const FInstancedStruct*>(StructPtr), OutForm, Hooks);
			}
			TArray<FName> Components;
			if (GetVectorComponents(Struct, Components))
			{
				OutForm = ReadVectorTuple(Struct, StructPtr, Components);
				return EReadResult::Value;
			}
			return ReadGenericStruct(Struct, StructPtr, OutForm, Hooks);
		}

		bool WriteArrayLike(UObject* Owner, FProperty* Property, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			if (Value.Kind != EDslFormKind::Array)
			{
				OutError = TEXT("expected an [array] literal");
				return false;
			}
			if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
			{
				// Build in scratch so a failing element leaves the live array untouched.
				FScratchValue Scratch(Property);
				FScriptArrayHelper Helper(ArrayProp, Scratch.Get());
				Helper.AddValues(Value.Items.Num());
				for (int32 i = 0; i < Value.Items.Num(); ++i)
				{
					if (!WriteValueIntoProperty(Owner, ArrayProp->Inner, Helper.GetElementPtr(i), Value.Items[i], OutError, Hooks))
					{
						return false;
					}
				}
				Scratch.CommitTo(ValuePtr);
				return true;
			}
			if (const FSetProperty* SetProp = CastField<FSetProperty>(Property))
			{
				// Scratch also discards the not-yet-rehashed state a failing element leaves behind.
				FScratchValue Scratch(Property);
				FScriptSetHelper Helper(SetProp, Scratch.Get());
				for (const FDslForm& Item : Value.Items)
				{
					const int32 Index = Helper.AddDefaultValue_Invalid_NeedsRehash();
					if (!WriteValueIntoProperty(Owner, SetProp->ElementProp, Helper.GetElementPtr(Index), Item, OutError, Hooks))
					{
						return false;
					}
					/** Rehash() rebuilds buckets but does not remove duplicate values. Reject duplicates
					 * before commit so later serialization cannot silently change the recorded value. */
					const void* NewElementPtr = Helper.GetElementPtr(Index);
					for (FScriptSetHelper::FIterator It = Helper.CreateIterator(); It; ++It)
					{
						const void* ElementPtr = Helper.GetElementPtr(It);
						if (ElementPtr != NewElementPtr && SetProp->ElementProp->Identical(ElementPtr, NewElementPtr, PPF_None))
						{
							OutError = FString::Printf(TEXT("[array] has a duplicate set element: %s"), *DescribeForm(Item));
							return false;
						}
					}
				}
				Helper.Rehash();
				Scratch.CommitTo(ValuePtr);
				return true;
			}
			OutError = TEXT("not a container property");
			return false;
		}

		// Any unrepresentable element rejects the whole container.
		EReadResult ReadArrayLike(const FProperty* Property, const void* ValuePtr, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			TArray<FDslForm> Items;
			if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
			{
				FScriptArrayHelper Helper(ArrayProp, ValuePtr);
				for (int32 i = 0; i < Helper.Num(); ++i)
				{
					FString Ignored;
					FDslForm ElementForm;
					if (ReadValueFromProperty(ArrayProp->Inner, Helper.GetElementPtr(i), nullptr, ElementForm, Ignored, Hooks) == EReadResult::Unsupported)
					{
						return EReadResult::Unsupported;
					}
					Items.Add(MoveTemp(ElementForm));
				}
			}
			else if (const FSetProperty* SetProp = CastField<FSetProperty>(Property))
			{
				FScriptSetHelper Helper(SetProp, ValuePtr);
				for (FScriptSetHelper::FIterator It = Helper.CreateIterator(); It; ++It)
				{
					FString Ignored;
					FDslForm ElementForm;
					if (ReadValueFromProperty(SetProp->ElementProp, Helper.GetElementPtr(It), nullptr, ElementForm, Ignored, Hooks) == EReadResult::Unsupported)
					{
						return EReadResult::Unsupported;
					}
					Items.Add(MoveTemp(ElementForm));
				}
			}
			OutForm = FDslForm::MakeArray(MoveTemp(Items));
			return EReadResult::Value;
		}

		// Preserve map text order, reject duplicate keys, and leave the live map untouched on failure.
		bool WriteMap(UObject* Owner, const FMapProperty* MapProp, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			const bool bMapForm = Value.Kind == EDslFormKind::List && Value.Items.Num() > 0
				&& Value.Items[0].Kind == EDslFormKind::Symbol
				// Value-form heads are case-sensitive.
				&& Value.Items[0].StringValue.Equals(TEXT("map"), ESearchCase::CaseSensitive);
			if (!bMapForm)
			{
				OutError = TEXT("expected a (map (Key Value) ...) form");
				return false;
			}
			// Build in scratch so any failing pair leaves the live map untouched.
			FScratchValue Scratch(MapProp);
			FScriptMapHelper Helper(MapProp, Scratch.Get());
			for (int32 i = 1; i < Value.Items.Num(); ++i)
			{
				const FDslForm& Pair = Value.Items[i];
				if (Pair.Kind != EDslFormKind::List || Pair.Items.Num() != 2)
				{
					OutError = FString::Printf(TEXT("(map ...) entries are (Key Value) pairs, got: %s"), *DescribeForm(Pair));
					return false;
				}
				const int32 Index = Helper.AddDefaultValue_Invalid_NeedsRehash();
				if (!WriteValueIntoProperty(Owner, MapProp->KeyProp, Helper.GetKeyPtr(Index), Pair.Items[0], OutError, Hooks)
					|| !WriteValueIntoProperty(Owner, MapProp->ValueProp, Helper.GetValuePtr(Index), Pair.Items[1], OutError, Hooks))
				{
					return false;
				}
				const void* NewKeyPtr = Helper.GetKeyPtr(Index);
				for (FScriptMapHelper::FIterator It = Helper.CreateIterator(); It; ++It)
				{
					const void* KeyPtr = Helper.GetKeyPtr(It);
					if (KeyPtr != NewKeyPtr && MapProp->KeyProp->Identical(KeyPtr, NewKeyPtr, PPF_None))
					{
						OutError = FString::Printf(TEXT("(map ...) has a duplicate key: %s"), *DescribeForm(Pair.Items[0]));
						return false;
					}
				}
			}
			Helper.Rehash();
			Scratch.CommitTo(ValuePtr);
			return true;
		}

		// Preserve iteration order and reject maps with any unrepresentable entry.
		EReadResult ReadMap(const FMapProperty* MapProp, const void* ValuePtr, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
		{
			FScriptMapHelper Helper(MapProp, const_cast<void*>(ValuePtr));
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(TEXT("map")));
			for (FScriptMapHelper::FIterator It = Helper.CreateIterator(); It; ++It)
			{
				FString Ignored;
				FDslForm KeyForm;
				FDslForm ValueForm;
				if (ReadValueFromProperty(MapProp->KeyProp, Helper.GetKeyPtr(It), nullptr, KeyForm, Ignored, Hooks) == EReadResult::Unsupported
					|| ReadValueFromProperty(MapProp->ValueProp, Helper.GetValuePtr(It), nullptr, ValueForm, Ignored, Hooks) == EReadResult::Unsupported)
				{
					return EReadResult::Unsupported;
				}
				Items.Add(FDslForm::MakeList({ MoveTemp(KeyForm), MoveTemp(ValueForm) }));
			}
			OutForm = FDslForm::MakeList(MoveTemp(Items));
			return EReadResult::Value;
		}

		bool IsInstancedSubobjectProperty(const FProperty* Property)
		{
			const FObjectProperty* ObjProp = CastField<FObjectProperty>(Property);
			return ObjProp && ObjProp->HasAnyPropertyFlags(CPF_PersistentInstance);
		}

		// The domain's field rule, or by default editable authored state that is not advanced, read-only or transient.
		TArray<FProperty*> SubobjectFields(const UClass* Class, const FDslPropertyCodecHooks* Hooks)
		{
			TArray<FProperty*> Properties;
			for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::IncludeSuper, EFieldIteratorFlags::ExcludeDeprecated); It; ++It)
			{
				FProperty* Property = *It;
				if (Hooks && Hooks->IsSubobjectField ? Hooks->IsSubobjectField(*Property)
					: Property->HasAnyPropertyFlags(CPF_Edit) && !Property->HasAnyPropertyFlags(CPF_AdvancedDisplay | CPF_EditConst | CPF_Transient))
				{
					Properties.Add(Property);
				}
			}
			return Properties;
		}

		// An instanced property's class selector: the live one whose MetaClass is the instance's class.
		FClassProperty* PairedSelector(const UClass* OwnerClass, const FObjectProperty* ObjProp)
		{
			for (TFieldIterator<FClassProperty> It(OwnerClass); It; ++It)
			{
				if (It->MetaClass == ObjProp->PropertyClass && !It->HasAnyPropertyFlags(CPF_Deprecated) && !It->HasMetaData(TEXT("DeprecatedProperty")))
				{
					return *It;
				}
			}
			return nullptr;
		}

		bool PairsAnInstancedProperty(const UClass* OwnerClass, const FClassProperty* ClassProp)
		{
			for (TFieldIterator<FObjectProperty> It(OwnerClass); It; ++It)
			{
				if (It->HasAnyPropertyFlags(CPF_PersistentInstance) && PairedSelector(OwnerClass, *It) == ClassProp)
				{
					return true;
				}
			}
			return false;
		}

		// A reference into the object's own subobjects, like an actor's root component, which the object rebuilds itself.
		bool SameOwnSubobject(const FProperty* Field, const UObject* A, const UObject* B)
		{
			const FObjectPropertyBase* ObjField = CastField<FObjectPropertyBase>(Field);
			const UObject* TargetA = ObjField ? ObjField->GetObjectPropertyValue_InContainer(A) : nullptr;
			const UObject* TargetB = ObjField ? ObjField->GetObjectPropertyValue_InContainer(B) : nullptr;
			return TargetA && TargetB && TargetA->IsIn(A) && TargetB->IsIn(B) && TargetA->GetPathName(A) == TargetB->GetPathName(B);
		}

		// Compare the fields the text carries, because recreated instances can have different object names.
		bool InstancedSubobjectsIdentical(const FObjectProperty* ObjProp, const void* A, const void* B, const FDslPropertyCodecHooks* Hooks)
		{
			const UObject* ObjectA = ObjProp->GetObjectPropertyValue(A);
			const UObject* ObjectB = ObjProp->GetObjectPropertyValue(B);
			if (ObjectA == ObjectB)
			{
				return true;
			}
			if (!ObjectA || !ObjectB || ObjectA->GetClass() != ObjectB->GetClass())
			{
				return false;
			}
			for (const FProperty* Field : SubobjectFields(ObjectA->GetClass(), Hooks))
			{
				// Apply the same name-independent comparison to nested instances.
				if (IsInstancedSubobjectProperty(Field))
				{
					if (!InstancedSubobjectsIdentical(CastField<FObjectProperty>(Field),
						Field->ContainerPtrToValuePtr<void>(ObjectA), Field->ContainerPtrToValuePtr<void>(ObjectB), Hooks))
					{
						return false;
					}
				}
				else if (!SameOwnSubobject(Field, ObjectA, ObjectB) && !Field->Identical_InContainer(ObjectA, ObjectB, 0, PPF_DeepCompareInstances))
				{
					return false;
				}
			}
			return true;
		}

		// Omit default fields, but reject the whole subobject if any authored field is unrepresentable.
		EReadResult ReadInstancedSubobject(const FObjectProperty* ObjProp, const void* ValuePtr, FDslForm& OutForm, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			const UObject* Instance = ObjProp->GetObjectPropertyValue(ValuePtr);
			if (!Instance)
			{
				OutForm = FDslForm::MakeSymbol(TEXT("null"));
				return EReadResult::Value;
			}
			const UClass* InstanceClass = Instance->GetClass();
			const UObject* ClassDefault = InstanceClass->GetDefaultObject();

			TArray<TPair<FString, FDslForm>> Values;
			for (const FProperty* Field : SubobjectFields(InstanceClass, Hooks))
			{
				if (SameOwnSubobject(Field, Instance, ClassDefault))
				{
					continue;
				}
				FDslForm FieldForm;
				FString FieldError;
				const void* FieldPtr = Field->ContainerPtrToValuePtr<void>(Instance);
				const void* FieldDefaultPtr = Field->ContainerPtrToValuePtr<void>(ClassDefault);
				const EReadResult Result = ReadValueFromProperty(Field, FieldPtr, FieldDefaultPtr, FieldForm, FieldError, Hooks);
				if (Result == EReadResult::AtDefault)
				{
					continue;
				}
				if (Result == EReadResult::Unsupported)
				{
					OutError = FString::Printf(TEXT("%s.%s: %s"), *InstanceClass->GetName(), *Field->GetAuthoredName(),
						FieldError.IsEmpty() ? TEXT("unsupported property kind") : *FieldError);
					return EReadResult::Unsupported;
				}
				Values.Add(TPair<FString, FDslForm>(Field->GetAuthoredName(), MoveTemp(FieldForm)));
			}
			Values.Sort([](const TPair<FString, FDslForm>& A, const TPair<FString, FDslForm>& B)
			{
				return A.Key < B.Key;
			});

			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(FString::Printf(TEXT("%s%s"), UE::GraphDsl::Values::ClassPrefix, *InstanceClass->GetPathName())));
			for (TPair<FString, FDslForm>& Value : Values)
			{
				// Field names are external names and retain backtick delimiters.
				Items.Add(FDslForm::MakeExternalName(FString::Printf(TEXT(":%s"), *Value.Key)));
				Items.Add(MoveTemp(Value.Value));
			}
			OutForm = FDslForm::MakeList(MoveTemp(Items));
			return EReadResult::Value;
		}

		// Populate a detached instance and install it only on success; failure leaves the live one.
		bool WriteDetachedInstance(UObject* Owner, const FObjectProperty* ObjProp, void* ValuePtr, UClass* NewClass,
			TFunctionRef<bool(UObject*)> PopulateFields, TFunctionRef<void(UObject*)> DiscardInstance)
		{
			UObject* Fresh = NewObject<UObject>(Owner, NewClass, NAME_None, Owner->GetMaskedFlags(RF_PropagateToSubObjects));
			Fresh->Modify();
			if (!PopulateFields(Fresh))
			{
				DiscardInstance(Fresh);
				return false;
			}
			if (UObject* Old = ObjProp->GetObjectPropertyValue(ValuePtr))
			{
				DiscardInstance(Old);
			}
			ObjProp->SetObjectPropertyValue(ValuePtr, Fresh);
			return true;
		}

		/**
		 * A paired class selector may recreate the instance in its change callback. Class changes use
		 * that instance when available; otherwise a detached instance is installed only after success.
		 * Same-class writes skip the callback and start from class defaults so omitted fields remain at
		 * the defaults used by the reader.
		 */
		bool WriteInstancedSubobject(UObject* Owner, const FObjectProperty* ObjProp, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			if (!Owner)
			{
				OutError = FString::Printf(TEXT("instanced subobject '%s' cannot be written without an owning object"), *ObjProp->GetName());
				return false;
			}

			// Nested instanced subobjects do not use their outer owner's class-selector pairing.
			const UClass* PropertyOwnerClass = ObjProp->GetOwner<UClass>();
			FClassProperty* TypeProp = PropertyOwnerClass && Owner->GetClass()->IsChildOf(PropertyOwnerClass)
				? PairedSelector(Owner->GetClass(), ObjProp) : nullptr;

			/**
			 * Clearing also clears the matching selector. A CPF_NoClear selector must remain populated
			 * because its editor customization dereferences the selected class.
			 */
			FString NullText;
			if (Forms::TryValueText(Value, NullText) && (NullText == TEXT("null") || NullText == TEXT("None")))
			{
				if (TypeProp && TypeProp->HasAnyPropertyFlags(CPF_NoClear))
				{
					OutError = FString::Printf(TEXT("'%s' cannot be cleared: its paired selector '%s' is NoClear"),
						*ObjProp->GetName(), *TypeProp->GetName());
					return false;
				}
				Owner->Modify();
				if (UObject* Old = ObjProp->GetObjectPropertyValue(ValuePtr))
				{
					Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
					Old->MarkAsGarbage();
				}
				ObjProp->SetObjectPropertyValue(ValuePtr, nullptr);
				if (TypeProp)
				{
					TypeProp->SetPropertyValue_InContainer(Owner, nullptr);
				}
				return true;
			}

			if (Value.Kind != EDslFormKind::List || Value.Items.Num() == 0)
			{
				OutError = FString::Printf(TEXT("expected (class:/path ...) or null for instanced subobject '%s'"), *ObjProp->GetName());
				return false;
			}
			FString Head;
			if (!Forms::TryValueText(Value.Items[0], Head) || !Head.StartsWith(Values::ClassPrefix, ESearchCase::CaseSensitive))
			{
				OutError = FString::Printf(TEXT("expected a class:/path head for instanced subobject '%s'"), *ObjProp->GetName());
				return false;
			}
			const FString ClassPath = Head.RightChop(FCString::Strlen(Values::ClassPrefix));
			if (!CheckPathFits(ClassPath, OutError))
			{
				return false;
			}
			UClass* NewClass = FSoftClassPath(ClassPath).ResolveClass();
			if (!NewClass)
			{
				NewClass = LoadClass<UObject>(nullptr, *ClassPath);
			}
			if (!NewClass || !NewClass->IsChildOf(ObjProp->PropertyClass))
			{
				OutError = FString::Printf(TEXT("'%s' is not a valid %s subclass"), *ClassPath, *ObjProp->PropertyClass->GetName());
				return false;
			}
			if (NewClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				// NewObject cannot safely instantiate abstract or obsolete classes.
				OutError = FString::Printf(TEXT("'%s' is abstract or deprecated and cannot be instantiated"), *ClassPath);
				return false;
			}

			// Validate the field list before any mutation so shape errors never touch the asset.
			struct FFieldWrite
			{
				FString Name;
				FProperty* Field;
				const FDslForm* Value;
			};
			TArray<FFieldWrite> FieldWrites;
			for (int32 i = 1; i < Value.Items.Num(); i += 2)
			{
				const FDslForm& KeyForm = Value.Items[i];
				if (!KeyForm.IsKeyword() || i + 1 >= Value.Items.Num())
				{
					OutError = FString::Printf(TEXT("malformed (class: ...) form for '%s'"), *ObjProp->GetName());
					return false;
				}
				const FString FieldName = KeyForm.KeywordBody();
				FProperty* Field = FindFieldByReadName(NewClass, FieldName);
				if (!Field)
				{
					OutError = FString::Printf(TEXT("%s has no property '%s'"), *NewClass->GetName(), *FieldName);
					return false;
				}
				FieldWrites.Add({FieldName, Field, &Value.Items[i + 1]});
			}

			// Nested replacements use the target instance as their owner.
			auto PopulateFields = [&FieldWrites, NewClass, &OutError, Hooks](UObject* Target) -> bool
			{
				for (const FFieldWrite& Write : FieldWrites)
				{
					if (!WriteValueIntoProperty(Target, Write.Field, Write.Field->ContainerPtrToValuePtr<void>(Target), *Write.Value, OutError, Hooks))
					{
						OutError = FString::Printf(TEXT("%s.%s: %s"), *NewClass->GetName(), *Write.Name, *OutError);
						return false;
					}
				}
				return true;
			};
			auto DiscardInstance = [](UObject* Instance)
			{
				Instance->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
				Instance->MarkAsGarbage();
			};

			Owner->Modify();
			if (TypeProp)
			{
				UObject* PreviousClass = TypeProp->GetPropertyValue_InContainer(Owner);
				UObject* Existing = ObjProp->GetObjectPropertyValue(ValuePtr);
				if (PreviousClass == NewClass && Existing && Existing->GetClass() == NewClass)
				{
					/** A same-class write uses a detached class-default instance. Calling the selector
					 * callback could introduce owner-specific values that the reader treats as non-default. */
					const EObjectFlags TemplateFlags = Existing->GetMaskedFlags(RF_ArchetypeObject);
					if (!WriteDetachedInstance(Owner, ObjProp, ValuePtr, NewClass, PopulateFields, DiscardInstance))
					{
						return false;
					}
					if (UObject* Installed = ObjProp->GetObjectPropertyValue(ValuePtr))
					{
						// Factory-built instances may be archetypes; the flag is not a field.
						Installed->SetFlags(TemplateFlags);
					}
					// Owners refresh caches on property events; notify without the selector fire.
					FPropertyChangedEvent InstanceEvent(const_cast<FObjectProperty*>(ObjProp), EPropertyChangeType::ValueSet);
					Owner->PostEditChangeProperty(InstanceEvent);
					return true;
				}
				TypeProp->SetPropertyValue_InContainer(Owner, NewClass);
				FPropertyChangedEvent ChangeEvent(TypeProp, EPropertyChangeType::ValueSet);
				Owner->PostEditChangeProperty(ChangeEvent);
				UObject* Instance = ObjProp->GetObjectPropertyValue(ValuePtr);
				if (Instance && Instance->GetClass() == NewClass)
				{
					/**
					 * The callback installed the live instance before its field values were written. A
					 * failed field therefore replaces it with a default instance of the requested class
					 * and notifies the owner to refresh any derived state.
					 */
					Instance->Modify();
					if (!PopulateFields(Instance))
					{
						DiscardInstance(Instance);
						ObjProp->SetObjectPropertyValue(ValuePtr,
							NewObject<UObject>(Owner, NewClass, NAME_None, Owner->GetMaskedFlags(RF_PropagateToSubObjects)));
						FPropertyChangedEvent InstanceEvent(const_cast<FObjectProperty*>(ObjProp), EPropertyChangeType::ValueSet);
						Owner->PostEditChangeProperty(InstanceEvent);
						return false;
					}
					return true;
				}
				/**
				 * The callback did not create the requested instance, so build a detached one. If a
				 * field fails, restore the selector to keep it consistent with the existing instance.
				 */
				if (!WriteDetachedInstance(Owner, ObjProp, ValuePtr, NewClass, PopulateFields, DiscardInstance))
				{
					TypeProp->SetPropertyValue_InContainer(Owner, PreviousClass);
					FPropertyChangedEvent RestoreEvent(TypeProp, EPropertyChangeType::ValueSet);
					Owner->PostEditChangeProperty(RestoreEvent);
					return false;
				}
				return true;
			}
			return WriteDetachedInstance(Owner, ObjProp, ValuePtr, NewClass, PopulateFields, DiscardInstance);
		}

		// Writes exactly one element's value; ArrayDim iteration is the caller's concern.
		bool WriteScalarValue(UObject* Owner, FProperty* Property, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(Property))
			{
				if (Value.Kind != EDslFormKind::Bool)
				{
					OutError = TEXT("expected a boolean");
					return false;
				}
				BoolProp->SetPropertyValue(ValuePtr, Value.bBoolValue);
				return true;
			}
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
			{
				int64 EnumValue = 0;
				if (!ResolveEnumValue(EnumProp->GetEnum(), Value, EnumValue, OutError))
				{
					return false;
				}
				EnumProp->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, EnumValue);
				return true;
			}
			if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property))
			{
				if (ByteProp->Enum)
				{
					int64 EnumValue = 0;
					if (!ResolveEnumValue(ByteProp->Enum, Value, EnumValue, OutError))
					{
						return false;
					}
					ByteProp->SetIntPropertyValue(ValuePtr, EnumValue);
					return true;
				}
				return WriteNumeric(ByteProp, ValuePtr, Value, OutError);
			}
			if (const FNumericProperty* Numeric = CastField<FNumericProperty>(Property))
			{
				return WriteNumeric(Numeric, ValuePtr, Value, OutError);
			}
			if (const FStrProperty* StrProp = CastField<FStrProperty>(Property))
			{
				FString Text;
				if (!Forms::TryValueText(Value, Text)) { OutError = TEXT("expected a string"); return false; }
				StrProp->SetPropertyValue(ValuePtr, Text);
				return true;
			}
			if (const FNameProperty* NameProp = CastField<FNameProperty>(Property))
			{
				FString Text;
				if (!Forms::TryValueText(Value, Text)) { OutError = TEXT("expected a name"); return false; }
				if (Text.Len() >= NAME_SIZE)
				{
					OutError = FString::Printf(TEXT("expected a name of at most %d characters, got %d"), NAME_SIZE - 1, Text.Len());
					return false;
				}
				NameProp->SetPropertyValue(ValuePtr, FName(*Text));
				return true;
			}
			if (const FTextProperty* TextProp = CastField<FTextProperty>(Property))
			{
				FString Text;
				if (!Forms::TryValueText(Value, Text)) { OutError = TEXT("expected text"); return false; }
				TextProp->SetPropertyValue(ValuePtr, EditedText(TextProp->GetPropertyValue(ValuePtr), Text, Owner));
				return true;
			}
			if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
			{
				return WriteStruct(Owner, StructProp->Struct, StructProp, ValuePtr, Value, OutError, Hooks);
			}
			if (IsInstancedSubobjectProperty(Property))
			{
				return WriteInstancedSubobject(Owner, CastField<FObjectProperty>(Property), ValuePtr, Value, OutError, Hooks);
			}
			if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Property))
			{
				/**
				 * Notify matching class-selector changes so the owner can recreate its instance. Do not
				 * notify an unchanged selector because its callback may erase fields already written.
				 */
				const FClassProperty* ClassProp = CastField<FClassProperty>(Property);
				UObject* PreviousClass = ClassProp ? ObjProp->GetObjectPropertyValue(ValuePtr) : nullptr;
				if (!WriteObjectRef(ObjProp, ValuePtr, Value, OutError))
				{
					return false;
				}
				if (ClassProp && Owner
					&& ClassProp->GetOwner<UClass>() && Owner->GetClass()->IsChildOf(ClassProp->GetOwner<UClass>())
					&& ObjProp->GetObjectPropertyValue(ValuePtr) != PreviousClass
					&& PairsAnInstancedProperty(Owner->GetClass(), ClassProp))
				{
					FPropertyChangedEvent ChangeEvent(Property, EPropertyChangeType::ValueSet);
					Owner->PostEditChangeProperty(ChangeEvent);
				}
				return true;
			}
			if (CastField<FArrayProperty>(Property) || CastField<FSetProperty>(Property))
			{
				return WriteArrayLike(Owner, Property, ValuePtr, Value, OutError, Hooks);
			}
			if (const FMapProperty* MapProp = CastField<FMapProperty>(Property))
			{
				return WriteMap(Owner, MapProp, ValuePtr, Value, OutError, Hooks);
			}

			// Retain UE text import as a fallback for uncommon property kinds.
			FString Text;
			if (Forms::TryValueText(Value, Text))
			{
				FStringOutputDevice Errors;
				if (Property->ImportText_Direct(*Text, ValuePtr, nullptr, PPF_None, &Errors))
				{
					return true;
				}
			}
			OutError = FString::Printf(TEXT("unsupported property kind for '%s'"), *Property->GetName());
			return false;
		}

		bool WriteValueIntoProperty(UObject* Owner, FProperty* Property, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			/** A fixed-size C array is one [array] form with exactly ArrayDim elements. All elements
			 * are written to scratch before commit. Fixed arrays of instanced subobjects or structs with
			 * custom hooks require per-element hook semantics and are not supported by this path. */
			if (Property->ArrayDim > 1)
			{
				if (Value.Kind != EDslFormKind::Array || Value.Items.Num() != Property->ArrayDim)
				{
					OutError = FString::Printf(TEXT("expected an [array] literal with %d elements for '%s'"),
						Property->ArrayDim, *Property->GetName());
					return false;
				}
				FScratchValue Scratch(Property);
				// Fixed-array scratch owns and commits every element together.
				Scratch.CopyAllFrom(ValuePtr);
				for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
				{
					void* ElementPtr = static_cast<uint8*>(Scratch.Get()) + Index * Property->GetElementSize();
					if (!WriteScalarValue(Owner, Property, ElementPtr, Value.Items[Index], OutError, Hooks))
					{
						return false;
					}
				}
				Scratch.CommitAllTo(ValuePtr);
				return true;
			}
			return WriteScalarValue(Owner, Property, ValuePtr, Value, OutError, Hooks);
		}

		// Reads one element; ReadValueFromProperty handles fixed arrays and default comparison.
		EReadResult ReadScalarValue(const FProperty* Property, const void* ValuePtr, FDslForm& OutForm, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			if (IsInstancedSubobjectProperty(Property))
			{
				return ReadInstancedSubobject(CastField<FObjectProperty>(Property), ValuePtr, OutForm, OutError, Hooks);
			}

			if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(Property))
			{
				OutForm = FDslForm::MakeBool(BoolProp->GetPropertyValue(ValuePtr));
				return EReadResult::Value;
			}
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
			{
				const int64 EnumValue = EnumProp->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
				OutForm = ReadEnumName(EnumProp->GetEnum(), EnumValue);
				return EReadResult::Value;
			}
			if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property))
			{
				if (ByteProp->Enum)
				{
					OutForm = ReadEnumName(ByteProp->Enum, ByteProp->GetSignedIntPropertyValue(ValuePtr));
					return EReadResult::Value;
				}
				OutForm = ReadNumeric(ByteProp, ValuePtr);
				return EReadResult::Value;
			}
			if (const FNumericProperty* Numeric = CastField<FNumericProperty>(Property))
			{
				OutForm = ReadNumeric(Numeric, ValuePtr);
				return EReadResult::Value;
			}
			if (const FStrProperty* StrProp = CastField<FStrProperty>(Property))
			{
				OutForm = FDslForm::MakeString(StrProp->GetPropertyValue(ValuePtr));
				return EReadResult::Value;
			}
			if (const FNameProperty* NameProp = CastField<FNameProperty>(Property))
			{
				OutForm = Values::BareOrString(NameProp->GetPropertyValue(ValuePtr).ToString());
				return EReadResult::Value;
			}
			if (const FTextProperty* TextProp = CastField<FTextProperty>(Property))
			{
				// Use source text so localized values do not read back in the editor's current language.
				OutForm = FDslForm::MakeString(TextProp->GetPropertyValue(ValuePtr).BuildSourceString());
				return EReadResult::Value;
			}
			if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
			{
				return ReadStruct(StructProp->Struct, StructProp, ValuePtr, OutForm, Hooks);
			}
			if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Property))
			{
				OutForm = ReadObjectRef(ObjProp, ValuePtr);
				return EReadResult::Value;
			}
			if (CastField<FArrayProperty>(Property) || CastField<FSetProperty>(Property))
			{
				return ReadArrayLike(Property, ValuePtr, OutForm, Hooks);
			}
			if (const FMapProperty* MapProp = CastField<FMapProperty>(Property))
			{
				return ReadMap(MapProp, ValuePtr, OutForm, Hooks);
			}

			// Pair the fallback ImportText path with UE text export.
			FString Text;
			Property->ExportTextItem_Direct(Text, ValuePtr, nullptr, nullptr, PPF_None);
			OutForm = FDslForm::MakeString(Text);
			return EReadResult::Value;
		}

		EReadResult ReadValueFromProperty(const FProperty* Property, const void* ValuePtr, const void* DefaultValuePtr, FDslForm& OutForm, FString& OutError, const FDslPropertyCodecHooks* Hooks)
		{
			// The shared at-default decision, so write-side omission can never disagree.
			if (DefaultValuePtr && IsPropertyAtDefault(Property, ValuePtr, DefaultValuePtr, Hooks))
			{
				return EReadResult::AtDefault;
			}
			/** A static array reads as one [array] form with exactly ArrayDim elements (see
			 * WriteValueIntoProperty); element 0 alone would hide every other slot's value. */
			if (Property->ArrayDim > 1)
			{
				TArray<FDslForm> Items;
				for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
				{
					const void* ElementPtr = static_cast<const uint8*>(ValuePtr) + Index * Property->GetElementSize();
					FDslForm ElementForm;
					if (ReadScalarValue(Property, ElementPtr, ElementForm, OutError, Hooks) == EReadResult::Unsupported)
					{
						return EReadResult::Unsupported;
					}
					Items.Add(MoveTemp(ElementForm));
				}
				OutForm = FDslForm::MakeArray(MoveTemp(Items));
				return EReadResult::Value;
			}
			return ReadScalarValue(Property, ValuePtr, OutForm, OutError, Hooks);
		}
	} // namespace

	bool WriteProperty(UObject* Object, FProperty* Property, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
	{
		if (!Object || !Property)
		{
			OutError = TEXT("null object or property");
			return false;
		}
		void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Object);
		return WriteValueIntoProperty(Object, Property, ValuePtr, Value, OutError, Hooks);
	}

	FText EditedText(const FText& Current, const FString& Source, const UObject* Owner)
	{
		if (Current.BuildSourceString().Equals(Source, ESearchCase::CaseSensitive))
		{
			return Current;
		}
		if (Source.IsEmpty())
		{
			return FText::GetEmpty();
		}
		const FTextId Id = FTextInspector::GetTextId(Current);
		FString Namespace;
		FString Key;
		TextNamespaceUtil::GetTextIdForEdit(Owner ? Owner->GetPackage() : nullptr, TextNamespaceUtil::ETextEditAction::SourceString, Source,
			Id.GetNamespace().ToString(), Id.GetKey().ToString(), Namespace, Key);
		return FText::AsLocalizable_Advanced(Namespace, Key, Source);
	}

	bool WritePropertyValue(FProperty* Property, void* ValuePtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks, UObject* Owner)
	{
		if (!Property || !ValuePtr)
		{
			OutError = TEXT("null property or value pointer");
			return false;
		}
		return WriteValueIntoProperty(Owner, Property, ValuePtr, Value, OutError, Hooks);
	}

	EReadResult ReadProperty(const UObject* Object, const FProperty* Property, const UObject* DefaultObject, FDslForm& OutForm, FString& OutError, const FDslPropertyCodecHooks* Hooks)
	{
		if (!Object || !Property)
		{
			OutError = TEXT("null object or property");
			return EReadResult::Unsupported;
		}
		const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Object);
		const void* DefaultValuePtr = nullptr;
		const UClass* OwnerClass = Property->GetOwnerClass();
		if (DefaultObject && OwnerClass && DefaultObject->GetClass()->IsChildOf(OwnerClass))
		{
			DefaultValuePtr = Property->ContainerPtrToValuePtr<void>(DefaultObject);
		}
		return ReadValueFromProperty(Property, ValuePtr, DefaultValuePtr, OutForm, OutError, Hooks);
	}

	EReadResult ReadPropertyValue(const FProperty* Property, const void* ValuePtr, const void* DefaultValuePtr, FDslForm& OutForm, FString& OutError, const FDslPropertyCodecHooks* Hooks)
	{
		if (!Property || !ValuePtr)
		{
			OutError = TEXT("null property or value pointer");
			return EReadResult::Unsupported;
		}
		return ReadValueFromProperty(Property, ValuePtr, DefaultValuePtr, OutForm, OutError, Hooks);
	}

	bool IsPropertyAtDefault(const FProperty* Property, const void* ValuePtr, const void* DefaultValuePtr, const FDslPropertyCodecHooks* Hooks)
	{
		if (!Property || !ValuePtr || !DefaultValuePtr)
		{
			return false;
		}
		// Recreated instances carry different object names, so compare the fields the text carries.
		if (IsInstancedSubobjectProperty(Property))
		{
			return InstancedSubobjectsIdentical(CastField<FObjectProperty>(Property), ValuePtr, DefaultValuePtr, Hooks);
		}
		/** Domains may define semantic equality for scalar struct properties. Static arrays keep the
		 * standard comparison because the hook receives only one element at a time. */
		const FStructProperty* StructProp = CastField<FStructProperty>(Property);
		if (StructProp && Hooks != nullptr && Hooks->IsCustomStructAtDefault && Property->ArrayDim == 1)
		{
			const TOptional<bool> Verdict = Hooks->IsCustomStructAtDefault(StructProp->Struct, ValuePtr, DefaultValuePtr);
			if (Verdict.IsSet())
			{
				return Verdict.GetValue();
			}
		}
		// Transient and deprecated fields have no text form, so they cannot move a struct off its default.
		if (StructProp && Property->ArrayDim == 1 && !(StructProp->Struct->StructFlags & STRUCT_IdenticalNative))
		{
			for (TFieldIterator<FProperty> It(StructProp->Struct); It; ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated) && !IsPropertyAtDefault(*It,
					It->ContainerPtrToValuePtr<void>(ValuePtr), It->ContainerPtrToValuePtr<void>(DefaultValuePtr), Hooks))
				{
					return false;
				}
			}
			return true;
		}
		/** FProperty::Identical compares one element; a static array (ArrayDim > 1) is only at
		 * default when every element is, and the loop must run even when the property-bag or
		 * instanced/custom-hook branches above never fired for it. */
		if (Property->ArrayDim > 1)
		{
			for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
			{
				const void* ElementValuePtr = static_cast<const uint8*>(ValuePtr) + Index * Property->GetElementSize();
				const void* ElementDefaultPtr = static_cast<const uint8*>(DefaultValuePtr) + Index * Property->GetElementSize();
				if (!Property->Identical(ElementValuePtr, ElementDefaultPtr, PPF_None))
				{
					return false;
				}
			}
			return true;
		}
		return Property->Identical(ValuePtr, DefaultValuePtr, PPF_None);
	}

	bool WriteStructValue(const UScriptStruct* Struct, void* StructPtr, const FDslForm& Value, FString& OutError, const FDslPropertyCodecHooks* Hooks)
	{
		FDslPropertyCodecHooks Bare = Hooks ? *Hooks : FDslPropertyCodecHooks();
		Bare.bNativeMakeBreak = true;
		return WriteStruct(nullptr, Struct, nullptr, StructPtr, Value, OutError, &Bare);
	}

	EReadResult ReadStructValue(const UScriptStruct* Struct, const void* StructPtr, FDslForm& OutForm, const FDslPropertyCodecHooks* Hooks)
	{
		FDslPropertyCodecHooks Bare = Hooks ? *Hooks : FDslPropertyCodecHooks();
		Bare.bNativeMakeBreak = true;
		return ReadStruct(Struct, nullptr, StructPtr, OutForm, &Bare);
	}

	UScriptStruct* TupleStruct(int32 Arity)
	{
		UScriptStruct* Found = nullptr;
		for (const FVectorFamily& Family : VectorFamilies())
		{
			if (Family.Components.Num() == Arity)
			{
				if (Found)
				{
					return nullptr;
				}
				Found = Family.Get();
			}
		}
		return Found;
	}
} // namespace UE::GraphDsl::Props
