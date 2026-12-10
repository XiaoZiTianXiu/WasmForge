// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintReferences/BlueprintPinTypeText.h"

#include "Algo/AnyOf.h"
#include "Algo/Find.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "Containers/ArrayView.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "UObject/Class.h"
#include "UObject/UnrealNames.h"

namespace UE::BlueprintReferences
{
	namespace
	{
		/**
		 * A pin type spells as the engine words it, except that a type backed by a class, struct or enum
		 * names that type the way type references do and then the category's word, e.g.
		 * "Pawn Object Reference" or "EMyFlags Bitmask Integer". The text therefore resolves back to the
		 * type it came from. A weak pointer spells as its strong type.
		 */
		enum class ETypeName : uint8
		{
			None,
			Class,
			Struct,
			Enum
		};

		struct FTypeKind
		{
			FName Category;
			FName SubCategory;
			// What names the type ahead of its word; None for a type the word alone spells.
			ETypeName Name = ETypeName::None;
			// The category whose engine wording, with SubCategory, is the word; Category when unset.
			FName WordCategory;

			FString Word() const
			{
				return UEdGraphSchema_K2::TerminalTypeToText(WordCategory.IsNone() ? Category : WordCategory,
					SubCategory, nullptr, false).BuildSourceString();
			}
		};

		// Every named terminal type. Soft kinds precede the plain suffixes they contain.
		TConstArrayView<FTypeKind> TypeKinds()
		{
			using K2 = UEdGraphSchema_K2;
			static const FTypeKind Kinds[] = {
				{ K2::PC_SoftObject, NAME_None, ETypeName::Class },
				{ K2::PC_SoftClass, NAME_None, ETypeName::Class },
				{ K2::PC_Object, NAME_None, ETypeName::Class },
				{ K2::PC_Class, NAME_None, ETypeName::Class },
				{ K2::PC_Interface, NAME_None, ETypeName::Class },
				{ K2::PC_Struct, NAME_None, ETypeName::Struct },
				{ K2::PC_Byte, NAME_None, ETypeName::Enum, K2::PC_Enum },
				{ K2::PC_Byte, K2::PSC_Bitmask, ETypeName::Enum },
				{ K2::PC_Int, K2::PSC_Bitmask, ETypeName::Enum },
				{ K2::PC_Byte, K2::PSC_Bitmask },
				{ K2::PC_Int, K2::PSC_Bitmask },
				{ K2::PC_Boolean, NAME_None },
				{ K2::PC_Byte, NAME_None },
				{ K2::PC_Int, NAME_None },
				{ K2::PC_Int64, NAME_None },
				{ K2::PC_Real, K2::PC_Float },
				{ K2::PC_Real, K2::PC_Double },
				{ K2::PC_Name, NAME_None },
				{ K2::PC_String, NAME_None },
				{ K2::PC_Text, NAME_None },
			};
			return Kinds;
		}

		UObject* ResolveTypeName(ETypeName Name, const FString& Spelling, FString& OutError)
		{
			switch (Name)
			{
			case ETypeName::Class: return ResolveTypeReference(Spelling, *UClass::StaticClass(), OutError);
			case ETypeName::Struct: return ResolveTypeReference(Spelling, *UScriptStruct::StaticClass(), OutError);
			case ETypeName::Enum: return ResolveTypeReference(Spelling, *UEnum::StaticClass(), OutError);
			default: return nullptr;
			}
		}

		/**
		 * Editor menus show a native type's display name, such as "Primitive Component"; the words spell its native name,
		 * "PrimitiveComponent". When the spaced spelling names nothing but the joined one does, that spelling is returned.
		 */
		FString NativeSpellingFor(ETypeName Name, const FString& Spelling)
		{
			// Only a native name is looked up: one holds no '/', and resolving a path, however it was spaced, can load an asset.
			const FString JoinedSpelling = Spelling.Replace(TEXT(" "), TEXT(""));
			if (!Spelling.Contains(TEXT(" ")) || JoinedSpelling.Contains(TEXT("/")))
			{
				return FString();
			}
			FString Ignored;
			const UObject* Joined = ResolveTypeName(Name, JoinedSpelling, Ignored);
			return Joined ? GetTypeReference(*Joined) : FString();
		}

		/** The words a pin type's container, map and by-reference spellings are made of. */
		struct FContainerWord
		{
			EPinContainerType Container;
			const TCHAR* Prefix;
		};

		const FContainerWord ContainerWords[] = {
			{ EPinContainerType::Array, TEXT("Array of ") },
			{ EPinContainerType::Set, TEXT("Set of ") },
			{ EPinContainerType::Map, TEXT("Map of ") },
		};

		// Type names hold no spaces, so a map's first separator divides its key from its value.
		constexpr const TCHAR* MapSeparator = TEXT(" to ");
		constexpr const TCHAR* ByRefSuffix = TEXT(" (by ref)");

		const TCHAR* ContainerPrefix(EPinContainerType Container)
		{
			return Algo::FindBy(ContainerWords, Container, &FContainerWord::Container)->Prefix;
		}

		// The engine already words the non-object-backed types the same way, so only those that name a type are spelled here.
		FString TerminalTypeText(FName Category, FName SubCategory, UObject* Object)
		{
			if (UClass* Class = Cast<UClass>(Object))
			{
				Object = Class->GetAuthoritativeClass();
			}
			const FTypeKind* Kind = Object
				? TypeKinds().FindByPredicate([Category, SubCategory](const FTypeKind& Row)
				{
					return Row.Name != ETypeName::None && Row.Category == Category && Row.SubCategory == SubCategory;
				})
				: nullptr;
			return Kind
				? FString::Printf(TEXT("%s %s"), *GetTypeReference(*Object), *Kind->Word())
				: UEdGraphSchema_K2::TerminalTypeToText(Category, SubCategory, Object, false).BuildSourceString();
		}
	}

	FString PinTypeToText(const FEdGraphPinType& PinType)
	{
		const FString Terminal = TerminalTypeText(PinType.PinCategory, PinType.PinSubCategory, PinType.PinSubCategoryObject.Get());
		const FEdGraphTerminalType& Value = PinType.PinValueType;
		// A container names its terminal types unchanged, so reading it back only strips the prefix.
		const FString Text = PinType.IsMap() ? ContainerPrefix(EPinContainerType::Map) + Terminal + MapSeparator
				+ TerminalTypeText(Value.TerminalCategory, Value.TerminalSubCategory, Value.TerminalSubCategoryObject.Get())
			: PinType.IsSet() ? ContainerPrefix(EPinContainerType::Set) + Terminal
			: PinType.IsArray() ? ContainerPrefix(EPinContainerType::Array) + Terminal
			: Terminal;
		return PinType.bIsReference ? Text + ByRefSuffix : Text;
	}

	namespace Private
	{
		const TCHAR* const NestedContainerError = TEXT("Blueprint pins cannot hold a container inside a container.");

		// A container prefix inside a container is refused before reading it, which also keeps the recursion at one level.
		bool StartsWithContainerPrefix(const FString& Text)
		{
			return Algo::AnyOf(ContainerWords, [&Text](const FContainerWord& Word) { return Text.StartsWith(Word.Prefix, ESearchCase::CaseSensitive); });
		}

		bool TryReadPinType(const FString& Text, FEdGraphPinType& OutPinType, FString& OutResolveError)
		{
			OutPinType = FEdGraphPinType();
			FString Key;
			FString Value;
			FEdGraphPinType ValueType;
			const FString MapPrefix = ContainerPrefix(EPinContainerType::Map);
			if (Text.StartsWith(MapPrefix, ESearchCase::CaseSensitive)
				&& Text.Mid(MapPrefix.Len()).Split(MapSeparator, &Key, &Value, ESearchCase::CaseSensitive))
			{
				if (StartsWithContainerPrefix(Key) || StartsWithContainerPrefix(Value))
				{
					OutResolveError = NestedContainerError;
					return false;
				}
			}
			if (Text.StartsWith(MapPrefix, ESearchCase::CaseSensitive)
				&& Text.Mid(MapPrefix.Len()).Split(MapSeparator, &Key, &Value, ESearchCase::CaseSensitive)
				&& TryReadPinType(Key, OutPinType, OutResolveError) && TryReadPinType(Value, ValueType, OutResolveError))
			{
				if (OutPinType.IsContainer() || ValueType.IsContainer())
				{
					OutResolveError = NestedContainerError;
					return false;
				}
				OutPinType.ContainerType = EPinContainerType::Map;
				OutPinType.PinValueType = FEdGraphTerminalType::FromPinType(ValueType);
				return true;
			}
			for (const FContainerWord& Container : ContainerWords)
			{
				// A map was read above; its prefix only reaches here when no separator followed.
				if (Container.Container != EPinContainerType::Map && Text.StartsWith(Container.Prefix, ESearchCase::CaseSensitive))
				{
					const FString Element = Text.Mid(FCString::Strlen(Container.Prefix));
					if (StartsWithContainerPrefix(Element))
					{
						OutResolveError = NestedContainerError;
						return false;
					}
					const bool bRead = TryReadPinType(Element, OutPinType, OutResolveError);
					if (bRead && OutPinType.IsContainer())
					{
						OutResolveError = NestedContainerError;
						return false;
					}
					OutPinType.ContainerType = Container.Container;
					return bRead;
				}
			}
			// The editor names the real category "Float" and gives a new one double precision, so the bare word reads as that.
			if (Text.Equals(UEdGraphSchema_K2::GetCategoryText(UEdGraphSchema_K2::PC_Real).BuildSourceString(), ESearchCase::CaseSensitive))
			{
				OutPinType.PinCategory = UEdGraphSchema_K2::PC_Real;
				OutPinType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
				return true;
			}
			for (const FTypeKind& Kind : TypeKinds())
			{
				// A named kind reads "<type> <word>"; the rest read as the word alone.
				const FString Word = Kind.Word();
				UObject* Object = nullptr;
				bool bMatch = false;
				if (Kind.Name == ETypeName::None)
				{
					bMatch = Text.Equals(Word, ESearchCase::CaseSensitive);
				}
				else if (Text.EndsWith(TEXT(" ") + Word, ESearchCase::CaseSensitive))
				{
					FString ResolveError;
					const FString Spelling = Text.LeftChop(Word.Len() + 1);
					Object = ResolveTypeName(Kind.Name, Spelling, ResolveError);
					bMatch = Object != nullptr;
					if (!bMatch && OutResolveError.IsEmpty())
					{
						OutResolveError = ResolveError;
						const FString NativeSpelling = NativeSpellingFor(Kind.Name, Spelling);
						if (!NativeSpelling.IsEmpty())
						{
							OutResolveError += FString::Printf(TEXT(" Types are spelled by their native name, not the name editor menus display: \"%s %s\"."),
								*NativeSpelling, *Word);
						}
					}
				}
				if (bMatch)
				{
					OutPinType.PinCategory = Kind.Category;
					OutPinType.PinSubCategory = Kind.SubCategory;
					OutPinType.PinSubCategoryObject = Object;
					return true;
				}
			}
			return false;
		}
	}

	bool PinTypeFromText(const FString& Text, FEdGraphPinType& OutPinType, FString& OutError)
	{
		FString ResolveError;
		// Reading splits and copies the text, so what can never name a type is refused before any of that.
		if (!CheckNameLength(Text, ResolveError))
		{
			OutError = FString::Printf(TEXT("\"%.40s...\" names no pin type: %s"), *Text, *ResolveError);
			return false;
		}
		FString Body = Text;
		const bool bByRef = Body.RemoveFromEnd(ByRefSuffix, ESearchCase::CaseSensitive);
		if (Private::TryReadPinType(Body, OutPinType, ResolveError))
		{
			OutPinType.bIsReference = bByRef;
			return true;
		}
		OutError = FString::Printf(TEXT("\"%s\" names no pin type"), *Text);
		if (!ResolveError.IsEmpty())
		{
			OutError += TEXT(": ") + ResolveError;
		}
		return false;
	}
}
