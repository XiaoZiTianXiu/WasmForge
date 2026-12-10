// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslSchemaForms.h"

#include "GraphDsl/DslFormatter.h"

#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/StrProperty.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::Schema
{
	FDslForm MakeDecl(const FString& Name, const FString& Type)
	{
		return FDslForm::MakeList({ FDslForm::MakeExternalName(Name), FDslForm::MakeSymbol(Type) });
	}

	FDslForm MakeDecl(const FString& Name, FDslForm TypeForm)
	{
		return FDslForm::MakeList({ FDslForm::MakeExternalName(Name), MoveTemp(TypeForm) });
	}

	FDslForm MakeSection(const FString& Head, TArray<FDslForm> Decls)
	{
		TArray<FDslForm> Items;
		Items.Reserve(Decls.Num() + 1);
		Items.Add(FDslForm::MakeSymbol(Head));
		Items.Append(MoveTemp(Decls));
		return FDslForm::MakeList(MoveTemp(Items));
	}

	FGraphDslNodeSchema MakeNodeSchema(const FString& NodeType,
		TArray<FDslForm> InDecls, TArray<FDslForm> OutDecls, TArray<FDslForm> ParamDecls,
		TArray<FString> DeterminingKeys)
	{
		TArray<FDslForm> Sections;
		if (!InDecls.IsEmpty())
		{
			Sections.Add(MakeSection(TEXT("in"), MoveTemp(InDecls)));
		}
		if (!OutDecls.IsEmpty())
		{
			Sections.Add(MakeSection(TEXT("out"), MoveTemp(OutDecls)));
		}
		if (!ParamDecls.IsEmpty())
		{
			Sections.Add(MakeSection(TEXT("params"), MoveTemp(ParamDecls)));
		}

		FGraphDslNodeSchema Result;
		Result.DeterminingKeys = MoveTemp(DeterminingKeys);
		if (!Result.DeterminingKeys.IsEmpty())
		{
			TArray<FDslForm> KeyAtoms;
			KeyAtoms.Reserve(Result.DeterminingKeys.Num());
			for (const FString& Key : Result.DeterminingKeys)
			{
				KeyAtoms.Add(FDslForm::MakeExternalName(Key));
			}
			Sections.Add(MakeSection(TEXT("determines"), MoveTemp(KeyAtoms)));
		}

		/** Format schema sections inline because a declaration name such as `else` may also be a
		 * reserved statement head and would otherwise trigger block formatting inside the declaration. */
		FString Text = TEXT("(node ") + FDslFormatter::FormatInline(FDslForm::MakeExternalName(NodeType));
		for (const FDslForm& Section : Sections)
		{
			Text += TEXT("\n  ") + FDslFormatter::FormatInline(Section);
		}
		Text += TEXT(")");
		Result.SchemaDslText = MoveTemp(Text);
		return Result;
	}

	namespace
	{
		FDslForm TypeFormAtDepth(const FProperty& Property, const FPropertyTypeHook& DialectHook, int32 Depth);

		FDslForm EnumTypeForm(const UEnum& Enum)
		{
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(TEXT("Enum")));
			for (int32 Index = 0; Index < Enum.NumEnums(); ++Index)
			{
				if (Enum.HasMetaData(TEXT("Hidden"), Index))
				{
					continue;
				}
				// Skip the conventional trailing MAX sentinel; it is not a writable enum value.
				if (Index == Enum.NumEnums() - 1 && Enum.GetNameStringByIndex(Index).EndsWith(TEXT("MAX"), ESearchCase::IgnoreCase))
				{
					continue;
				}
				Items.Add(FDslForm::MakeSymbol(Enum.GetNameStringByIndex(Index)));
			}
			return FDslForm::MakeList(MoveTemp(Items));
		}

		bool CoreStructToken(const UScriptStruct* Struct, FString& OutToken)
		{
			if (Struct == TBaseStructure<FVector>::Get()) { OutToken = TEXT("Vector"); }
			else if (Struct == TBaseStructure<FVector2D>::Get()) { OutToken = TEXT("Vector2"); }
			else if (Struct == TBaseStructure<FVector4>::Get()) { OutToken = TEXT("Vector4"); }
			else if (Struct == TBaseStructure<FRotator>::Get()) { OutToken = TEXT("Rotator"); }
			else if (Struct == TBaseStructure<FQuat>::Get()) { OutToken = TEXT("Quaternion"); }
			else if (Struct == TBaseStructure<FTransform>::Get()) { OutToken = TEXT("Transform"); }
			else { return false; }
			return true;
		}

		FDslForm StructTypeForm(const FStructProperty& Property, const FPropertyTypeHook& DialectHook, int32 Depth)
		{
			const UScriptStruct* Struct = Property.Struct;
			if (Struct == nullptr)
			{
				return FDslForm::MakeSymbol(Property.GetCPPType(nullptr, 0));
			}
			FString CoreToken;
			if (CoreStructToken(Struct, CoreToken))
			{
				return FDslForm::MakeSymbol(CoreToken);
			}
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(TEXT("Struct")));
			Items.Add(FDslForm::MakeSymbol(Struct->GetName()));
			// List fields only for the outer property; nested structs are represented by name.
			if (Depth == 0)
			{
				for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper, EFieldIteratorFlags::ExcludeDeprecated); It; ++It)
				{
					if (!It->HasAnyPropertyFlags(CPF_Edit) || It->HasAnyPropertyFlags(CPF_EditConst | CPF_Transient))
					{
						continue;
					}
					Items.Add(MakeDecl(It->GetAuthoredName(), TypeFormAtDepth(**It, DialectHook, Depth + 1)));
				}
			}
			return FDslForm::MakeList(MoveTemp(Items));
		}

		FDslForm ReferenceTypeForm(const TCHAR* Head, const UClass* Type)
		{
			return FDslForm::MakeList({
				FDslForm::MakeSymbol(Head),
				FDslForm::MakeSymbol(Type ? Type->GetPathName() : TEXT("Object")) });
		}

		FDslForm TypeFormAtDepth(const FProperty& Property, const FPropertyTypeHook& DialectHook, int32 Depth)
		{
			FDslForm Hooked;
			if (DialectHook && DialectHook(Property, Hooked))
			{
				return Hooked;
			}

			if (Property.IsA<FBoolProperty>()) { return FDslForm::MakeSymbol(TEXT("Bool")); }
			if (Property.IsA<FIntProperty>()) { return FDslForm::MakeSymbol(TEXT("Int")); }
			if (Property.IsA<FInt64Property>()) { return FDslForm::MakeSymbol(TEXT("Int64")); }
			if (Property.IsA<FInt8Property>()) { return FDslForm::MakeSymbol(TEXT("Int8")); }
			if (Property.IsA<FInt16Property>()) { return FDslForm::MakeSymbol(TEXT("Int16")); }
			if (Property.IsA<FUInt16Property>()) { return FDslForm::MakeSymbol(TEXT("UInt16")); }
			if (Property.IsA<FUInt32Property>()) { return FDslForm::MakeSymbol(TEXT("UInt32")); }
			if (Property.IsA<FUInt64Property>()) { return FDslForm::MakeSymbol(TEXT("UInt64")); }
			if (Property.IsA<FFloatProperty>()) { return FDslForm::MakeSymbol(TEXT("Float")); }
			if (Property.IsA<FDoubleProperty>()) { return FDslForm::MakeSymbol(TEXT("Double")); }
			if (Property.IsA<FStrProperty>()) { return FDslForm::MakeSymbol(TEXT("String")); }
			if (Property.IsA<FNameProperty>()) { return FDslForm::MakeSymbol(TEXT("Name")); }
			if (Property.IsA<FTextProperty>()) { return FDslForm::MakeSymbol(TEXT("Text")); }

			if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
			{
				if (const UEnum* Enum = EnumProperty->GetEnum())
				{
					return EnumTypeForm(*Enum);
				}
			}
			if (const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property))
			{
				if (const UEnum* Enum = ByteProperty->Enum)
				{
					return EnumTypeForm(*Enum);
				}
				return FDslForm::MakeSymbol(TEXT("Byte"));
			}
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
			{
				return StructTypeForm(*StructProperty, DialectHook, Depth);
			}

			if (const FClassProperty* ClassProperty = CastField<FClassProperty>(&Property))
			{
				return ReferenceTypeForm(TEXT("Class"), ClassProperty->MetaClass);
			}
			if (const FSoftClassProperty* SoftClassProperty = CastField<FSoftClassProperty>(&Property))
			{
				return ReferenceTypeForm(TEXT("SoftClass"), SoftClassProperty->MetaClass);
			}
			if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(&Property))
			{
				return ReferenceTypeForm(TEXT("SoftObject"), SoftObjectProperty->PropertyClass);
			}
			if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(&Property))
			{
				const bool bInstanced = Property.HasAnyPropertyFlags(CPF_PersistentInstance | CPF_InstancedReference);
				return ReferenceTypeForm(bInstanced ? TEXT("Instanced") : TEXT("Object"), ObjectProperty->PropertyClass);
			}

			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
			{
				return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("Array")),
					TypeFormAtDepth(*ArrayProperty->Inner, DialectHook, Depth + 1) });
			}
			if (const FSetProperty* SetProperty = CastField<FSetProperty>(&Property))
			{
				return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("Set")),
					TypeFormAtDepth(*SetProperty->ElementProp, DialectHook, Depth + 1) });
			}
			if (const FMapProperty* MapProperty = CastField<FMapProperty>(&Property))
			{
				return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("Map")),
					TypeFormAtDepth(*MapProperty->KeyProp, DialectHook, Depth + 1),
					TypeFormAtDepth(*MapProperty->ValueProp, DialectHook, Depth + 1) });
			}

			return FDslForm::MakeSymbol(Property.GetCPPType());
		}
	}

	FDslForm PropertyTypeForm(const FProperty& Property, const FPropertyTypeHook& DialectHook)
	{
		return TypeFormAtDepth(Property, DialectHook, 0);
	}
}
