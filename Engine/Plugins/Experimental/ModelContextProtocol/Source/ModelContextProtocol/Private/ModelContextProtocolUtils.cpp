// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolUtils.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolVersion.h"
#include "Containers/StringConv.h"
#include "String/ParseTokens.h"
#include "HttpServerRequest.h"
#include "JsonDomBuilder.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::ModelContextProtocol::Private
{
	bool IsHttpFieldNameToken(const FString& Value)
	{
		if (Value.IsEmpty()) { return false; }
		for (const TCHAR Character : Value)
		{
			const bool bIsLetter = (Character >= TEXT('a') && Character <= TEXT('z')) || (Character >= TEXT('A') && Character <= TEXT('Z'));
			const bool bIsDigit = Character >= TEXT('0') && Character <= TEXT('9');
			const bool bIsSymbol = Character != TEXT('\0') && FCString::Strchr(TEXT("!#$%&'*+-.^_`|~"), Character) != nullptr;
			if (!bIsLetter && !bIsDigit && !bIsSymbol) { return false; }
		}
		return true;
	}

	FStringView TrimHttpOptionalWhitespace(FStringView Value)
	{
		while (!Value.IsEmpty() && (Value[0] == TEXT(' ') || Value[0] == TEXT('\t')))
		{
			Value.RightChopInline(1);
		}
		while (!Value.IsEmpty() && (Value[Value.Len() - 1] == TEXT(' ') || Value[Value.Len() - 1] == TEXT('\t')))
		{
			Value.LeftChopInline(1);
		}
		return Value;
	}

	bool IsMetadataKeyValid(FStringView Key)
	{
		const auto IsAsciiLetter = [](TCHAR Character) { return (Character >= TEXT('A') && Character <= TEXT('Z')) || (Character >= TEXT('a') && Character <= TEXT('z')); };
		const auto IsAsciiAlphanumeric = [&IsAsciiLetter](TCHAR Character) { return IsAsciiLetter(Character) || (Character >= TEXT('0') && Character <= TEXT('9')); };
		int32 NameStart = 0;
		int32 SlashIndex = INDEX_NONE;
		if (Key.FindChar(TEXT('/'), SlashIndex))
		{
			bool bLabelStart = true;
			for (int32 Index = 0; Index < SlashIndex; ++Index)
			{
				const TCHAR Character = Key[Index];
				if (Character == TEXT('.'))
				{
					if (bLabelStart || !IsAsciiAlphanumeric(Key[Index - 1]))
					{
						return false;
					}
					bLabelStart = true;
				}
				else
				{
					if (bLabelStart ? !IsAsciiLetter(Character) : (!IsAsciiAlphanumeric(Character) && Character != TEXT('-')))
					{
						return false;
					}
					bLabelStart = false;
				}
			}
			if (bLabelStart || !IsAsciiAlphanumeric(Key[SlashIndex - 1]))
			{
				return false;
			}
			NameStart = SlashIndex + 1;
		}

		if (NameStart == Key.Len())
		{
			return true;
		}
		if (!IsAsciiAlphanumeric(Key[NameStart]) || !IsAsciiAlphanumeric(Key[Key.Len() - 1]))
		{
			return false;
		}
		for (int32 Index = NameStart + 1; Index < Key.Len() - 1; ++Index)
		{
			const TCHAR Character = Key[Index];
			if (!IsAsciiAlphanumeric(Character) && Character != TEXT('-') && Character != TEXT('_') && Character != TEXT('.'))
			{
				return false;
			}
		}
		return true;
	}

	bool IsTraceParentValid(FStringView Value)
	{
		if (Value.Len() < 55 || Value[2] != TEXT('-') || Value[35] != TEXT('-') || Value[52] != TEXT('-'))
		{
			return false;
		}
		for (int32 Index = 0; Index < 55; ++Index)
		{
			if (Index == 2 || Index == 35 || Index == 52) { continue; }
			const TCHAR Character = Value[Index];
			if (!((Character >= TEXT('0') && Character <= TEXT('9')) || (Character >= TEXT('a') && Character <= TEXT('f'))))
			{
				return false;
			}
		}
		if (Value.Left(2) == TEXT("ff") || Value.Mid(3, 32) == TEXT("00000000000000000000000000000000") || Value.Mid(36, 16) == TEXT("0000000000000000"))
		{
			return false;
		}
		return Value.Len() == 55 || (Value.Left(2) != TEXT("00") && Value[55] == TEXT('-'));
	}

	bool IsTraceStateValid(FStringView Value)
	{
		const auto IsKeyPartValid = [](FStringView Key, int32 MaximumLength, bool bAllowLeadingDigit)
		{
			if (Key.IsEmpty() || Key.Len() > MaximumLength)
			{
				return false;
			}
			for (int32 Index = 0; Index < Key.Len(); ++Index)
			{
				const TCHAR Character = Key[Index];
				const bool bLetter = Character >= TEXT('a') && Character <= TEXT('z');
				const bool bDigit = Character >= TEXT('0') && Character <= TEXT('9');
				if (Index == 0 ? (!bLetter && !(bAllowLeadingDigit && bDigit)) : (!bLetter && !bDigit && Character != TEXT('_') && Character != TEXT('-') && Character != TEXT('*') && Character != TEXT('/')))
				{
					return false;
				}
			}
			return true;
		};
		int32 MemberCount = 0;
		bool bValid = true;
		TArray<FStringView, TInlineAllocator<32>> Keys;
		UE::String::ParseTokens(Value, TEXT(','), [&](FStringView Member)
		{
			if (!bValid) { return; }
			Member = TrimHttpOptionalWhitespace(Member);
			if (Member.IsEmpty()) { return; }
			if (++MemberCount > 32)
			{
				bValid = false;
				return;
			}
			int32 EqualsIndex = INDEX_NONE;
			if (!Member.FindChar(TEXT('='), EqualsIndex))
			{
				bValid = false;
				return;
			}
			const FStringView Key = Member.Left(EqualsIndex);
			const FStringView MemberValue = Member.RightChop(EqualsIndex + 1);
			int32 TenantSeparator = INDEX_NONE;
			const bool bKeyValid = Key.FindChar(TEXT('@'), TenantSeparator) ? (IsKeyPartValid(Key.Left(TenantSeparator), 241, true) && IsKeyPartValid(Key.RightChop(TenantSeparator + 1), 14, false)) : IsKeyPartValid(Key, 256, false);
			if (!bKeyValid || Keys.Contains(Key) || MemberValue.IsEmpty() || MemberValue.Len() > 256)
			{
				bValid = false;
				return;
			}
			Keys.Add(Key);
			for (const TCHAR Character : MemberValue)
			{
				if (Character < 0x20 || Character > 0x7e || Character == TEXT('='))
				{
					bValid = false;
					return;
				}
			}
		});
		return bValid;
	}

	bool IsBaggageValid(FStringView Value)
	{
		const auto IsKeyValid = [](FStringView Key)
		{
			if (Key.IsEmpty()) { return false; }
			for (const TCHAR Character : Key)
			{
				const bool bLetter = (Character >= TEXT('A') && Character <= TEXT('Z')) || (Character >= TEXT('a') && Character <= TEXT('z'));
				const bool bDigit = Character >= TEXT('0') && Character <= TEXT('9');
				int32 Index = INDEX_NONE;
				if (!bLetter && !bDigit && !FStringView(TEXT("!#$%&'*+-.^_`|~")).FindChar(Character, Index))
				{
					return false;
				}
			}
			return true;
		};
		int32 MemberCount = 0;
		bool bValid = true;
		UE::String::ParseTokens(Value, TEXT(','), [&](FStringView Member)
		{
			if (!bValid) { return; }
			if (++MemberCount > 180)
			{
				bValid = false;
				return;
			}
			bool bFirst = true;
			UE::String::ParseTokens(Member, TEXT(';'), [&](FStringView Property)
			{
				if (!bValid) { return; }
				Property = TrimHttpOptionalWhitespace(Property);
				int32 EqualsIndex = INDEX_NONE;
				const bool bHasValue = Property.FindChar(TEXT('='), EqualsIndex);
				const FStringView Key = TrimHttpOptionalWhitespace(bHasValue ? Property.Left(EqualsIndex) : Property);
				if (!IsKeyValid(Key) || (bFirst && !bHasValue))
				{
					bValid = false;
					return;
				}
				bFirst = false;
				if (!bHasValue) { return; }
				const FStringView PropertyValue = TrimHttpOptionalWhitespace(Property.RightChop(EqualsIndex + 1));
				for (int32 Index = 0; Index < PropertyValue.Len(); ++Index)
				{
					const TCHAR Character = PropertyValue[Index];
					if (Character < 0x21 || Character > 0x7e || Character == TEXT('"') || Character == TEXT('\\'))
					{
						bValid = false;
						return;
					}
					if (Character == TEXT('%'))
					{
						if (Index + 2 >= PropertyValue.Len() || PropertyValue[Index + 1] > 0x7f || PropertyValue[Index + 2] > 0x7f || !FChar::IsHexDigit(PropertyValue[Index + 1]) || !FChar::IsHexDigit(PropertyValue[Index + 2]))
						{
							bValid = false;
							return;
						}
						Index += 2;
					}
				}
			});
		});
		return bValid;
	}

	bool IsObjectMetadataValid(const FJsonObject& Object, EProtocolVersion Version)
	{
		const FStringView MetadataField = TEXT("_meta");
		const TSharedPtr<FJsonValue>* MetadataValue = Object.Values.FindByHash(GetTypeHash(MetadataField), MetadataField);
		if (!MetadataValue)
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* MetadataObject = nullptr;
		if (!MetadataValue->IsValid() || !(*MetadataValue)->TryGetObject(MetadataObject) || !MetadataObject->IsValid())
		{
			return false;
		}
		if (Version != EProtocolVersion::Version2024_11_05)
		{
			for (const auto& Field : (*MetadataObject)->Values)
			{
				const FStringView Key = MakeStringView(Field.Key);
				if (!IsMetadataKeyValid(Key))
				{
					return false;
				}
				if (Version == EProtocolVersion::Version2026_07_28)
				{
					const auto ValidateValue = Key.Equals(TEXT("traceparent"), ESearchCase::CaseSensitive) ? &IsTraceParentValid : Key.Equals(TEXT("tracestate"), ESearchCase::CaseSensitive) ? &IsTraceStateValid : Key.Equals(TEXT("baggage"), ESearchCase::CaseSensitive) ? &IsBaggageValid : nullptr;
					if (ValidateValue)
					{
						FString Value;
						if (!Field.Value.IsValid() || Field.Value->Type != EJson::String || !Field.Value->TryGetString(Value) || !ValidateValue(MakeStringView(Value)))
						{
							return false;
						}
					}
				}
			}
		}
		return true;
	}

	bool HasValidOptionalFieldType(const FJsonObject& Object, const TCHAR* Name, EJson Type)
	{
		const TSharedPtr<FJsonValue>* Value = Object.Values.Find(Name);
		if (!Value) { return true; }
		if (!Value->IsValid() || (*Value)->Type != Type) { return false; }
		const TSharedPtr<FJsonObject>* NestedObject = nullptr;
		return Type != EJson::Object || ((*Value)->TryGetObject(NestedObject) && NestedObject->IsValid());
	}

	bool AreToolSchemaFieldsValid(const FJsonObject& Schema, EProtocolVersion Version)
	{
		if ((Version == EProtocolVersion::Version2025_11_25 || Version == EProtocolVersion::Version2026_07_28) && !HasValidOptionalFieldType(Schema, TEXT("$schema"), EJson::String)) { return false; }
		if (Version == EProtocolVersion::Version2026_07_28) { return true; }
		if (!HasValidOptionalFieldType(Schema, TEXT("properties"), EJson::Object) || !HasValidOptionalFieldType(Schema, TEXT("required"), EJson::Array)) { return false; }
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (Schema.TryGetObjectField(TEXT("properties"), Properties))
		{
			for (const auto& Property : (*Properties)->Values)
			{
				const TSharedPtr<FJsonObject>* PropertySchema = nullptr;
				if (!Property.Value.IsValid() || !Property.Value->TryGetObject(PropertySchema) || !PropertySchema->IsValid()) { return false; }
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
		if (Schema.TryGetArrayField(TEXT("required"), Required))
		{
			for (const TSharedPtr<FJsonValue>& Name : *Required) { if (!Name.IsValid() || Name->Type != EJson::String) { return false; } }
		}
		return true;
	}

	bool AreToolAnnotationsValid(const FJsonObject& Tool, EProtocolVersion Version)
	{
		if (Version == EProtocolVersion::Version2024_11_05) { return true; }
		const TSharedPtr<FJsonObject>* Annotations = nullptr;
		if (!Tool.TryGetObjectField(TEXT("annotations"), Annotations)) { return !Tool.HasField(TEXT("annotations")); }
		if (!HasValidOptionalFieldType(**Annotations, TEXT("title"), EJson::String)) { return false; }
		for (const TCHAR* Hint : {TEXT("readOnlyHint"), TEXT("destructiveHint"), TEXT("idempotentHint"), TEXT("openWorldHint")})
		{
			if (!HasValidOptionalFieldType(**Annotations, Hint, EJson::Boolean)) { return false; }
		}
		return true;
	}

	bool IsAsciiLetter(TCHAR Character)
	{
		return (Character >= TEXT('A') && Character <= TEXT('Z')) || (Character >= TEXT('a') && Character <= TEXT('z'));
	}

	bool IsAsciiDigit(TCHAR Character)
	{
		return Character >= TEXT('0') && Character <= TEXT('9');
	}

	bool IsAsciiHexDigit(TCHAR Character)
	{
		return IsAsciiDigit(Character) || (Character >= TEXT('A') && Character <= TEXT('F')) || (Character >= TEXT('a') && Character <= TEXT('f'));
	}

	bool IsUriComponentValid(FStringView Component, FStringView AdditionalCharacters, bool bAllowPercentEncoding = true)
	{
		static constexpr FStringView UnreservedCharacters = TEXT("-._~");
		static constexpr FStringView SubDelimiterCharacters = TEXT("!$&'()*+,;=");
		for (int32 Index = 0; Index < Component.Len(); ++Index)
		{
			const TCHAR Character = Component[Index];
			const bool bAlphanumeric = IsAsciiLetter(Character) || IsAsciiDigit(Character);
			int32 CharacterIndex = INDEX_NONE;
			if (bAlphanumeric || UnreservedCharacters.FindChar(Character, CharacterIndex) || SubDelimiterCharacters.FindChar(Character, CharacterIndex) || AdditionalCharacters.FindChar(Character, CharacterIndex))
			{
				continue;
			}
			if (!bAllowPercentEncoding || Character != TEXT('%') || Index + 2 >= Component.Len() || !IsAsciiHexDigit(Component[Index + 1]) || !IsAsciiHexDigit(Component[Index + 2]))
			{
				return false;
			}
			Index += 2;
		}
		return true;
	}

	bool IsIpv4AddressValid(FStringView Address)
	{
		int32 OctetCount = 0;
		int32 OctetStart = 0;
		for (int32 Index = 0; Index <= Address.Len(); ++Index)
		{
			if (Index != Address.Len() && Address[Index] != TEXT('.'))
			{
				continue;
			}
			const FStringView Octet = Address.Mid(OctetStart, Index - OctetStart);
			if (Octet.IsEmpty() || Octet.Len() > 3 || (Octet.Len() > 1 && Octet[0] == TEXT('0')))
			{
				return false;
			}
			int32 Value = 0;
			for (const TCHAR Character : Octet)
			{
				if (!IsAsciiDigit(Character))
				{
					return false;
				}
				Value = Value * 10 + Character - TEXT('0');
			}
			if (Value > 255)
			{
				return false;
			}
			++OctetCount;
			OctetStart = Index + 1;
		}
		return OctetCount == 4;
	}

	bool IsIpv6SectionValid(FStringView Section, bool bAllowIpv4Address, int32& OutComponentCount)
	{
		OutComponentCount = 0;
		if (Section.IsEmpty())
		{
			return true;
		}
		int32 ComponentStart = 0;
		for (int32 Index = 0; Index <= Section.Len(); ++Index)
		{
			if (Index != Section.Len() && Section[Index] != TEXT(':'))
			{
				continue;
			}
			const FStringView Component = Section.Mid(ComponentStart, Index - ComponentStart);
			if (Component.IsEmpty())
			{
				return false;
			}
			int32 DotIndex = INDEX_NONE;
			if (Component.FindChar(TEXT('.'), DotIndex))
			{
				if (!bAllowIpv4Address || Index != Section.Len() || !IsIpv4AddressValid(Component))
				{
					return false;
				}
				OutComponentCount += 2;
			}
			else
			{
				if (Component.Len() > 4)
				{
					return false;
				}
				for (const TCHAR Character : Component)
				{
					if (!IsAsciiHexDigit(Character))
					{
						return false;
					}
				}
				++OutComponentCount;
			}
			ComponentStart = Index + 1;
		}
		return true;
	}

	bool IsIpv6AddressValid(FStringView Address)
	{
		const int32 CompressionIndex = Address.Find(TEXT("::"));
		if (CompressionIndex == INDEX_NONE)
		{
			int32 ComponentCount = 0;
			return IsIpv6SectionValid(Address, true, ComponentCount) && ComponentCount == 8;
		}
		if (Address.RightChop(CompressionIndex + 2).Contains(TEXT("::")))
		{
			return false;
		}
		const FStringView Left = Address.Left(CompressionIndex);
		const FStringView Right = Address.RightChop(CompressionIndex + 2);
		int32 LeftComponentCount = 0;
		int32 RightComponentCount = 0;
		return IsIpv6SectionValid(Left, false, LeftComponentCount) && IsIpv6SectionValid(Right, true, RightComponentCount) && LeftComponentCount + RightComponentCount < 8;
	}

	bool IsIpLiteralValid(FStringView Literal)
	{
		if (Literal.Len() >= 4 && (Literal[0] == TEXT('v') || Literal[0] == TEXT('V')))
		{
			int32 DotIndex = INDEX_NONE;
			if (!Literal.FindChar(TEXT('.'), DotIndex) || DotIndex == 1 || DotIndex == Literal.Len() - 1)
			{
				return false;
			}
			for (int32 Index = 1; Index < DotIndex; ++Index)
			{
				if (!IsAsciiHexDigit(Literal[Index]))
				{
					return false;
				}
			}
			return IsUriComponentValid(Literal.RightChop(DotIndex + 1), TEXT(":"), false);
		}
		return IsIpv6AddressValid(Literal);
	}

	bool IsUriAuthorityValid(FStringView Authority)
	{
		int32 AtIndex = INDEX_NONE;
		if (Authority.FindChar(TEXT('@'), AtIndex))
		{
			int32 AdditionalAtIndex = INDEX_NONE;
			if (!IsUriComponentValid(Authority.Left(AtIndex), TEXT(":")) || Authority.RightChop(AtIndex + 1).FindChar(TEXT('@'), AdditionalAtIndex))
			{
				return false;
			}
			Authority.RightChopInline(AtIndex + 1);
		}

		FStringView Port;
		if (Authority.StartsWith(TEXT("[")))
		{
			int32 ClosingBracketIndex = INDEX_NONE;
			if (!Authority.FindChar(TEXT(']'), ClosingBracketIndex) || !IsIpLiteralValid(Authority.Mid(1, ClosingBracketIndex - 1)))
			{
				return false;
			}
			const FStringView Remainder = Authority.RightChop(ClosingBracketIndex + 1);
			if (!Remainder.IsEmpty())
			{
				if (Remainder[0] != TEXT(':'))
				{
					return false;
				}
				Port = Remainder.RightChop(1);
			}
		}
		else
		{
			FStringView Host;
			int32 ColonIndex = INDEX_NONE;
			if (Authority.FindChar(TEXT(':'), ColonIndex))
			{
				Host = Authority.Left(ColonIndex);
				Port = Authority.RightChop(ColonIndex + 1);
				int32 AdditionalColonIndex = INDEX_NONE;
				if (Port.FindChar(TEXT(':'), AdditionalColonIndex))
				{
					return false;
				}
			}
			else
			{
				Host = Authority;
			}
			if (!IsUriComponentValid(Host, FStringView()))
			{
				return false;
			}
		}
		for (const TCHAR Character : Port)
		{
			if (!IsAsciiDigit(Character))
			{
				return false;
			}
		}
		return true;
	}

	bool IsUriValid(FStringView Uri)
	{
		int32 SchemeSeparatorIndex = INDEX_NONE;
		if (!Uri.FindChar(TEXT(':'), SchemeSeparatorIndex) || SchemeSeparatorIndex == 0 || !IsAsciiLetter(Uri[0]))
		{
			return false;
		}
		for (int32 Index = 1; Index < SchemeSeparatorIndex; ++Index)
		{
			const TCHAR Character = Uri[Index];
			if (!IsAsciiLetter(Character) && !IsAsciiDigit(Character) && Character != TEXT('+') && Character != TEXT('-') && Character != TEXT('.'))
			{
				return false;
			}
		}

		FStringView Remainder = Uri.RightChop(SchemeSeparatorIndex + 1);
		int32 FragmentSeparatorIndex = INDEX_NONE;
		if (Remainder.FindChar(TEXT('#'), FragmentSeparatorIndex))
		{
			const FStringView Fragment = Remainder.RightChop(FragmentSeparatorIndex + 1);
			int32 AdditionalFragmentSeparatorIndex = INDEX_NONE;
			if (Fragment.FindChar(TEXT('#'), AdditionalFragmentSeparatorIndex) || !IsUriComponentValid(Fragment, TEXT(":/?@")))
			{
				return false;
			}
			Remainder = Remainder.Left(FragmentSeparatorIndex);
		}

		int32 QuerySeparatorIndex = INDEX_NONE;
		if (Remainder.FindChar(TEXT('?'), QuerySeparatorIndex))
		{
			if (!IsUriComponentValid(Remainder.RightChop(QuerySeparatorIndex + 1), TEXT(":/?@")))
			{
				return false;
			}
			Remainder = Remainder.Left(QuerySeparatorIndex);
		}

		if (Remainder.StartsWith(TEXT("//")))
		{
			Remainder.RightChopInline(2);
			int32 PathSeparatorIndex = INDEX_NONE;
			if (!Remainder.FindChar(TEXT('/'), PathSeparatorIndex))
			{
				return IsUriAuthorityValid(Remainder);
			}
			if (!IsUriAuthorityValid(Remainder.Left(PathSeparatorIndex)))
			{
				return false;
			}
			Remainder.RightChopInline(PathSeparatorIndex);
		}
		return IsUriComponentValid(Remainder, TEXT(":/@"));
	}


	bool AreIconsValid(const FJsonObject& Object)
	{
		if (!HasValidOptionalFieldType(Object, TEXT("icons"), EJson::Array)) { return false; }
		const TArray<TSharedPtr<FJsonValue>>* Icons = nullptr;
		if (Object.TryGetArrayField(TEXT("icons"), Icons))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Icons)
			{
				const TSharedPtr<FJsonObject>* Icon = nullptr;
				if (!Value.IsValid() || !Value->TryGetObject(Icon) || !Icon->IsValid()) { return false; }
				if (!(*Icon)->HasTypedField<EJson::String>(TEXT("src")) || !HasValidOptionalFieldType(**Icon, TEXT("mimeType"), EJson::String) || !HasValidOptionalFieldType(**Icon, TEXT("sizes"), EJson::Array) || !HasValidOptionalFieldType(**Icon, TEXT("theme"), EJson::String)) { return false; }
				if (!IsUriValid((*Icon)->GetStringField(TEXT("src")))) { return false; }
				const TArray<TSharedPtr<FJsonValue>>* Sizes = nullptr;
				if ((*Icon)->TryGetArrayField(TEXT("sizes"), Sizes))
				{
					for (const TSharedPtr<FJsonValue>& Size : *Sizes)
					{
						if (!Size.IsValid() || Size->Type != EJson::String) { return false; }
					}
				}
				if (const TSharedPtr<FJsonValue> Theme = (*Icon)->TryGetField(TEXT("theme")))
				{
					if (!Theme->AsString().Equals(TEXT("dark"), ESearchCase::CaseSensitive) && !Theme->AsString().Equals(TEXT("light"), ESearchCase::CaseSensitive)) { return false; }
				}
			}
		}
		return true;
	}

	bool AreAnnotationsValid(const FJsonObject& Object, EProtocolVersion Version)
	{
		if (!HasValidOptionalFieldType(Object, TEXT("annotations"), EJson::Object)) { return false; }
		const TSharedPtr<FJsonObject>* Annotations = nullptr;
		if (!Object.TryGetObjectField(TEXT("annotations"), Annotations)) { return true; }
		if (!HasValidOptionalFieldType(**Annotations, TEXT("audience"), EJson::Array) || !HasValidOptionalFieldType(**Annotations, TEXT("priority"), EJson::Number)) { return false; }
		const TArray<TSharedPtr<FJsonValue>>* Audience = nullptr;
		if ((*Annotations)->TryGetArrayField(TEXT("audience"), Audience))
		{
			for (const TSharedPtr<FJsonValue>& Role : *Audience)
			{
				FString Name;
				if (!Role.IsValid() || Role->Type != EJson::String || !Role->TryGetString(Name) || (!Name.Equals(TEXT("user"), ESearchCase::CaseSensitive) && !Name.Equals(TEXT("assistant"), ESearchCase::CaseSensitive))) { return false; }
			}
		}
		double Priority = 0;
		if ((*Annotations)->TryGetNumberField(TEXT("priority"), Priority) && (!FMath::IsFinite(Priority) || Priority < 0 || Priority > 1)) { return false; }
		return Version == EProtocolVersion::Version2024_11_05 || HasValidOptionalFieldType(**Annotations, TEXT("lastModified"), EJson::String);
	}

	bool IsResourceDescriptorValid(const FJsonObject& Resource, EProtocolVersion Version)
	{
		if (!Resource.HasTypedField<EJson::String>(TEXT("uri")) || !Resource.HasTypedField<EJson::String>(TEXT("name")) || !AreAnnotationsValid(Resource, Version)) { return false; }
		if (!IsUriValid(Resource.GetStringField(TEXT("uri")))) { return false; }
		for (const TCHAR* Name : {TEXT("description"), TEXT("mimeType")})
		{
			if (!HasValidOptionalFieldType(Resource, Name, EJson::String)) { return false; }
		}
		if (Version != EProtocolVersion::Version2024_11_05 && !HasValidOptionalFieldType(Resource, TEXT("title"), EJson::String)) { return false; }
		if (!HasValidOptionalFieldType(Resource, TEXT("size"), EJson::Number)) { return false; }
		double Size = 0;
		if (Resource.TryGetNumberField(TEXT("size"), Size) && (!FMath::IsFinite(Size) || FMath::TruncToDouble(Size) != Size)) { return false; }
		return (Version != EProtocolVersion::Version2025_11_25 && Version != EProtocolVersion::Version2026_07_28) || AreIconsValid(Resource);
	}

	bool AreResourceContentsValid(const FJsonObject& Resource)
	{
		const bool bHasText = Resource.HasTypedField<EJson::String>(TEXT("text"));
		const bool bHasBlob = Resource.HasTypedField<EJson::String>(TEXT("blob"));
		return Resource.HasTypedField<EJson::String>(TEXT("uri")) && IsUriValid(Resource.GetStringField(TEXT("uri"))) && (bHasText || bHasBlob) && (!bHasBlob || IsCanonicalBase64(Resource.GetStringField(TEXT("blob")))) && HasValidOptionalFieldType(Resource, TEXT("mimeType"), EJson::String);
	}

	bool AreResultFieldsValid(const FJsonObject& Result, EProtocolVersion Version, const FString& Method)
	{
		if (!IsObjectMetadataValid(Result, Version))
		{
			return false;
		}
		const bool bContent = Method.Equals(Methods::ToolsCall, ESearchCase::CaseSensitive);
		if (bContent && !Result.HasTypedField<EJson::Array>(TEXT("content")))
		{
			return false;
		}
		if (bContent)
		{
			if (!HasValidOptionalFieldType(Result, TEXT("isError"), EJson::Boolean)) { return false; }
			if ((Version == EProtocolVersion::Version2025_06_18 || Version == EProtocolVersion::Version2025_11_25) && !HasValidOptionalFieldType(Result, TEXT("structuredContent"), EJson::Object)) { return false; }
		}
		const bool bResourceContents = Method.Equals(Methods::ResourcesRead, ESearchCase::CaseSensitive);
		if (Version == EProtocolVersion::Version2024_11_05 && !bContent && !bResourceContents)
		{
			return true;
		}
		FStringView ArrayField;
		if (bContent)
		{
			ArrayField = TEXT("content");
		}
		else if (Method.Equals(Methods::ToolsList, ESearchCase::CaseSensitive))
		{
			ArrayField = TEXT("tools");
		}
		else if (Method.Equals(Methods::ResourcesList, ESearchCase::CaseSensitive))
		{
			ArrayField = TEXT("resources");
		}
		else if (Method.Equals(Methods::ResourcesRead, ESearchCase::CaseSensitive))
		{
			ArrayField = TEXT("contents");
		}
		else
		{
			return true;
		}

		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Result.TryGetArrayField(ArrayField, Items))
		{
			for (const TSharedPtr<FJsonValue>& Item : *Items)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (!Item.IsValid() || !Item->TryGetObject(Object) || !Object->IsValid())
				{
					if (bContent || bResourceContents)
					{
						return false;
					}
					continue;
				}
				bool bEmbeddedResource = false;
				const TSharedPtr<FJsonObject>* Resource = nullptr;
				if (bContent)
				{
					FString Type;
					if (!(*Object)->HasTypedField<EJson::String>(TEXT("type")) || !(*Object)->TryGetStringField(TEXT("type"), Type))
					{
						return false;
					}
					if (Type.Equals(TEXT("text"), ESearchCase::CaseSensitive) && !(*Object)->HasTypedField<EJson::String>(TEXT("text")))
					{
						return false;
					}
					bEmbeddedResource = Type.Equals(TEXT("resource"), ESearchCase::CaseSensitive);
					const bool bSupportedType = bEmbeddedResource || Type.Equals(TEXT("text"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("image"), ESearchCase::CaseSensitive) || (Version != EProtocolVersion::Version2024_11_05 && (Type.Equals(TEXT("audio"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("resource_link"), ESearchCase::CaseSensitive)));
					if (!bSupportedType)
					{
						return false;
					}
					if ((Type.Equals(TEXT("image"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("audio"), ESearchCase::CaseSensitive)) && (!(*Object)->HasTypedField<EJson::String>(TEXT("data")) || !(*Object)->HasTypedField<EJson::String>(TEXT("mimeType"))))
					{
						return false;
					}
					if ((Type.Equals(TEXT("image"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("audio"), ESearchCase::CaseSensitive)) && !IsCanonicalBase64((*Object)->GetStringField(TEXT("data"))))
					{
						return false;
					}
					if (Type.Equals(TEXT("resource_link"), ESearchCase::CaseSensitive))
					{
						if (!IsResourceDescriptorValid(**Object, Version)) { return false; }
					}
					else if (!AreAnnotationsValid(**Object, Version)) { return false; }
					if (bEmbeddedResource)
					{
						if (!(*Object)->TryGetObjectField(TEXT("resource"), Resource) || !Resource->IsValid() || !AreResourceContentsValid(**Resource))
						{
							return false;
						}
					}
				}
				if (bResourceContents && !AreResourceContentsValid(**Object)) { return false; }
				if (Version == EProtocolVersion::Version2024_11_05)
				{
					continue;
				}
				if (!IsObjectMetadataValid(**Object, Version))
				{
					return false;
				}
				if (bEmbeddedResource && !IsObjectMetadataValid(**Resource, Version))
				{
					return false;
				}
			}
		}
		return true;
	}

	bool IsParameterHeaderSchemaValid(const TSharedPtr<FJsonObject>& InputSchema)
	{
		struct FSchemaPosition
		{
			TSharedPtr<FJsonObject> Schema;
			int32 PropertyContext;
		};
		TArray<FSchemaPosition> Pending = {{InputSchema, 0}};
		TSet<TPair<const FJsonObject*, int32>> Visited;
		TSet<FString> HeaderNames;
		while (!Pending.IsEmpty())
		{
			const FSchemaPosition Position = Pending.Pop(EAllowShrinking::No);
			if (!Position.Schema.IsValid()) { continue; }
			const TPair<const FJsonObject*, int32> Identity(Position.Schema.Get(), Position.PropertyContext);
			if (Visited.Contains(Identity))
			{
				// Shared property paths must also mark descendant annotations as duplicates without expanding the graph.
				if (Position.PropertyContext == 1) { Pending.Add({Position.Schema, 2}); }
				continue;
			}
			Visited.Add(Identity);
			if (Position.Schema->HasField(TEXT("x-mcp-header")))
			{
				FString Name;
				FString Type;
				const TSharedPtr<FJsonValue> HeaderName = Position.Schema->TryGetField(TEXT("x-mcp-header"));
				const TSharedPtr<FJsonValue> PropertyType = Position.Schema->TryGetField(TEXT("type"));
				if (Position.PropertyContext != 1 || !HeaderName.IsValid() || HeaderName->Type != EJson::String || !HeaderName->TryGetString(Name) || !IsHttpFieldNameToken(Name) || !PropertyType.IsValid() || PropertyType->Type != EJson::String || !PropertyType->TryGetString(Type) || (!Type.Equals(TEXT("string"), ESearchCase::CaseSensitive) && !Type.Equals(TEXT("integer"), ESearchCase::CaseSensitive) && !Type.Equals(TEXT("boolean"), ESearchCase::CaseSensitive)) || HeaderNames.Contains(Name.ToLower())) { return false; }
				HeaderNames.Add(Name.ToLower());
			}
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (Position.Schema->TryGetObjectField(TEXT("properties"), Properties) && Properties->IsValid())
			{
				for (const auto& Property : (*Properties)->Values)
				{
					if (Property.Value.IsValid() && Property.Value->Type == EJson::Object) { Pending.Add({Property.Value->AsObject(), Position.PropertyContext == 0 ? 1 : Position.PropertyContext}); }
				}
			}
			for (const TCHAR* Keyword : {TEXT("items"), TEXT("contains"), TEXT("unevaluatedItems"), TEXT("additionalProperties"), TEXT("propertyNames"), TEXT("unevaluatedProperties"), TEXT("not"), TEXT("if"), TEXT("then"), TEXT("else"), TEXT("contentSchema")})
			{
				const TSharedPtr<FJsonObject>* Subschema = nullptr;
				if (Position.Schema->TryGetObjectField(Keyword, Subschema) && Subschema->IsValid()) { Pending.Add({*Subschema, -1}); }
			}
			for (const TCHAR* Keyword : {TEXT("allOf"), TEXT("anyOf"), TEXT("oneOf"), TEXT("prefixItems")})
			{
				const TArray<TSharedPtr<FJsonValue>>* Subschemas = nullptr;
				if (!Position.Schema->TryGetArrayField(Keyword, Subschemas) || Subschemas == nullptr) { continue; }
				for (const TSharedPtr<FJsonValue>& Subschema : *Subschemas)
				{
					if (Subschema.IsValid() && Subschema->Type == EJson::Object) { Pending.Add({Subschema->AsObject(), -1}); }
				}
			}
			for (const TCHAR* Keyword : {TEXT("patternProperties"), TEXT("dependentSchemas"), TEXT("$defs"), TEXT("definitions")})
			{
				const TSharedPtr<FJsonObject>* Subschemas = nullptr;
				if (!Position.Schema->TryGetObjectField(Keyword, Subschemas) || !Subschemas->IsValid()) { continue; }
				for (const auto& Subschema : (*Subschemas)->Values)
				{
					if (Subschema.Value.IsValid() && Subschema.Value->Type == EJson::Object) { Pending.Add({Subschema.Value->AsObject(), -1}); }
				}
			}
		}
		return true;
	}

	bool AreClientCapabilitiesValid(const FJsonObject& Capabilities, EProtocolVersion Version)
	{
		for (const TCHAR* Name : {TEXT("roots"), TEXT("sampling")})
		{
			if (!HasValidOptionalFieldType(Capabilities, Name, EJson::Object)) { return false; }
		}
		auto AreSettingsValid = [&Capabilities](const TCHAR* Name)
		{
			const TSharedPtr<FJsonValue> Settings = Capabilities.TryGetField(Name);
			if (!Settings.IsValid()) { return true; }
			if (Settings->Type != EJson::Object) { return false; }
			for (const auto& Setting : Settings->AsObject()->Values)
			{
				if (!Setting.Value.IsValid() || Setting.Value->Type != EJson::Object) { return false; }
			}
			return true;
		};
		if (!AreSettingsValid(TEXT("experimental"))) { return false; }
		switch (Version)
		{
			case EProtocolVersion::Version2024_11_05:
			case EProtocolVersion::Version2025_06_18:
			case EProtocolVersion::Version2025_11_25:
			{
				const TSharedPtr<FJsonObject>* Roots = nullptr;
				if (Capabilities.TryGetObjectField(TEXT("roots"), Roots) && !HasValidOptionalFieldType(**Roots, TEXT("listChanged"), EJson::Boolean)) { return false; }
				break;
			}
			case EProtocolVersion::Version2026_07_28:
				if (!AreSettingsValid(TEXT("extensions"))) { return false; }
				if (const TSharedPtr<FJsonObject>* Extensions = nullptr; Capabilities.TryGetObjectField(TEXT("extensions"), Extensions))
				{
					for (const auto& Extension : (*Extensions)->Values)
					{
						if (!Extension.Key.ToView().Contains(TEXT("/"), ESearchCase::CaseSensitive) || !IsMetadataKeyValid(Extension.Key)) { return false; }
					}
				}
				break;
			default:
				checkNoEntry();
				return false;
		}
		if (Version == EProtocolVersion::Version2025_06_18 || Version == EProtocolVersion::Version2025_11_25 || Version == EProtocolVersion::Version2026_07_28)
		{
			if (!HasValidOptionalFieldType(Capabilities, TEXT("elicitation"), EJson::Object)) { return false; }
		}
		if (Version == EProtocolVersion::Version2025_11_25 || Version == EProtocolVersion::Version2026_07_28)
		{
			const TSharedPtr<FJsonObject>* Sampling = nullptr;
			if (Capabilities.TryGetObjectField(TEXT("sampling"), Sampling))
			{
				if (!HasValidOptionalFieldType(**Sampling, TEXT("context"), EJson::Object) || !HasValidOptionalFieldType(**Sampling, TEXT("tools"), EJson::Object)) { return false; }
			}
			const TSharedPtr<FJsonObject>* Elicitation = nullptr;
			if (Capabilities.TryGetObjectField(TEXT("elicitation"), Elicitation))
			{
				if (!HasValidOptionalFieldType(**Elicitation, TEXT("form"), EJson::Object) || !HasValidOptionalFieldType(**Elicitation, TEXT("url"), EJson::Object)) { return false; }
			}
		}
		if (Version == EProtocolVersion::Version2025_11_25)
		{
			if (!HasValidOptionalFieldType(Capabilities, TEXT("tasks"), EJson::Object)) { return false; }
			const TSharedPtr<FJsonObject>* Tasks = nullptr;
			if (Capabilities.TryGetObjectField(TEXT("tasks"), Tasks))
			{
				for (const TCHAR* Name : {TEXT("cancel"), TEXT("list"), TEXT("requests")})
				{
					if (!HasValidOptionalFieldType(**Tasks, Name, EJson::Object)) { return false; }
				}
				const TSharedPtr<FJsonObject>* Requests = nullptr;
				if ((*Tasks)->TryGetObjectField(TEXT("requests"), Requests))
				{
					for (const TCHAR* Name : {TEXT("elicitation"), TEXT("sampling")})
					{
						if (!HasValidOptionalFieldType(**Requests, Name, EJson::Object)) { return false; }
					}
					const TSharedPtr<FJsonObject>* Elicitation = nullptr;
					if ((*Requests)->TryGetObjectField(TEXT("elicitation"), Elicitation) && !HasValidOptionalFieldType(**Elicitation, TEXT("create"), EJson::Object)) { return false; }
					const TSharedPtr<FJsonObject>* Sampling = nullptr;
					if ((*Requests)->TryGetObjectField(TEXT("sampling"), Sampling) && !HasValidOptionalFieldType(**Sampling, TEXT("createMessage"), EJson::Object)) { return false; }
				}
			}
		}
		return true;
	}

	bool IsClientInfoValid(const FJsonObject& ClientInfo, EProtocolVersion Version)
	{
		if (!ClientInfo.HasTypedField<EJson::String>(TEXT("name")) || !ClientInfo.HasTypedField<EJson::String>(TEXT("version"))) { return false; }
		switch (Version)
		{
			case EProtocolVersion::Version2024_11_05:
				return true;
			case EProtocolVersion::Version2025_06_18:
				return HasValidOptionalFieldType(ClientInfo, TEXT("title"), EJson::String);
			case EProtocolVersion::Version2025_11_25:
			case EProtocolVersion::Version2026_07_28:
				break;
			default:
				checkNoEntry();
				return false;
		}
		for (const TCHAR* Name : {TEXT("title"), TEXT("description"), TEXT("websiteUrl")})
		{
			if (!HasValidOptionalFieldType(ClientInfo, Name, EJson::String)) { return false; }
		}
		return AreIconsValid(ClientInfo);
	}


	bool GetProtocolVersionFromRequestHeaders(const FHttpServerRequest& Request, FString& OutProtocolVersion)
	{
		if (const TArray<FString>* Headers = Request.Headers.Find(McpProtocolVersionHeader))
		{
			OutProtocolVersion = Headers->Num() == 1 ? (*Headers)[0] : FString();
			return true;
		}
		return false;
	}

	/** Every response from this endpoint differs by request Origin, and an absent Access-Control-Allow-Origin is itself one of those variants, so the negative answers carry this too. */
	void AddVaryOriginHeader(FHttpServerResponse& Response)
	{
		Response.Headers.Add(VaryHeader, {OriginHeader});
	}

	/** Echoing the one accepted Origin rather than "*" grants exactly what ValidateOriginHeader already allowed and nothing wider. */
	void AddCorsHeaders(FHttpServerResponse& Response, const FString& AllowedOrigin)
	{
		AddVaryOriginHeader(Response);
		Response.Headers.Add(AccessControlAllowOriginHeader, {AllowedOrigin});

		// Mcp-Session-Id is not a CORS-safelisted response header, so without this a browser client cannot read the session it was just issued.
		Response.Headers.Add(AccessControlExposeHeadersHeader, {McpSessionIdHeader});
	}

	/** Access-Control-Allow-Headers must name every request header the transport sends, or the browser blocks the real request before it is ever issued. The origin grant itself comes from MakeCorsResultCallback, like every other response. */
	TUniquePtr<FHttpServerResponse> CreatePreflightResponse(const FHttpServerRequest& Request)
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;

		Response->Headers.Add(AccessControlAllowMethodsHeader, {CorsPermittedMethods});
		FString AllowedHeaders = FString::Printf(TEXT("Content-Type, Accept, %s, %s, %s, %s"), McpSessionIdHeader, McpProtocolVersionHeader, McpMethodHeader, McpNameHeader);
		TSet<FString> ParameterHeaderNames;
		if (const TArray<FString>* RequestedHeaderLines = Request.Headers.Find(AccessControlRequestHeadersHeader))
		{
			for (const FString& RequestedHeaderLine : *RequestedHeaderLines)
			{
				UE::String::ParseTokens(RequestedHeaderLine, TEXT(','), [&AllowedHeaders, &ParameterHeaderNames](FStringView RequestedHeader)
				{
					RequestedHeader = TrimHttpOptionalWhitespace(RequestedHeader);
					const FString HeaderName(RequestedHeader);
					if (RequestedHeader.StartsWith(TEXT("Mcp-Param-"), ESearchCase::IgnoreCase) && IsHttpFieldNameToken(HeaderName) && !ParameterHeaderNames.Contains(HeaderName.ToLower()))
					{
						ParameterHeaderNames.Add(HeaderName.ToLower());
						AllowedHeaders += TEXT(", ");
						AllowedHeaders += HeaderName;
					}
				});
			}
		}
		Response->Headers.Add(AccessControlAllowHeadersHeader, {MoveTemp(AllowedHeaders)});
		Response->Headers.Add(AccessControlMaxAgeHeader, {PreflightMaxAgeSeconds});

		return Response;
	}

	/** Answers a plain OPTIONS carrying no Origin, which is a capability probe rather than a preflight, so RFC 9110 asks for the method list instead of the CORS block. */
	TUniquePtr<FHttpServerResponse> CreateOptionsProbeResponse()
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;

		Response->Headers.Add(AllowHeader, {ServedMethods});

		return Response;
	}

	EJsonValidationResult ParseJsonRequestBody(const TArray<uint8>& InRequestBody, TSharedPtr<FJsonObject>& OutBodyObject)
	{
		const FUtf8StringView IncomingRequestBody(reinterpret_cast<const UTF8CHAR*>(InRequestBody.GetData()), InRequestBody.Num());
		const EJsonValidationResult ValidationResult = ValidateJsonSyntax(IncomingRequestBody, MaximumJsonContainerDepth);
		if (ValidationResult != EJsonValidationResult::Valid)
		{
			return ValidationResult;
		}
		const TSharedRef<TJsonReader<UTF8CHAR>> JsonReader = TJsonReaderFactory<UTF8CHAR>::CreateFromView(IncomingRequestBody);
		TSharedPtr<FJsonValue> BodyValue;
		if (FJsonSerializer::Deserialize(JsonReader, BodyValue, FJsonSerializer::EFlags::StoreNumbersAsStrings))
		{
			if (BodyValue->Type == EJson::Object)
			{
				OutBodyObject = BodyValue->AsObject();
			}
			return EJsonValidationResult::Valid;
		}

		// The JSON reader accepts only object or array roots, so scalar syntax needs an enclosing array.
		FUtf8String WrappedBody(UTF8TEXT("["));
		WrappedBody.Append(IncomingRequestBody);
		WrappedBody.Append(UTF8TEXT("]"));
		TArray<TSharedPtr<FJsonValue>> Values;
		return FJsonSerializer::Deserialize(TJsonReaderFactory<UTF8CHAR>::CreateFromView(WrappedBody), Values) && Values.Num() == 1 && Values[0]->Type != EJson::Object && Values[0]->Type != EJson::Array ? EJsonValidationResult::Valid : EJsonValidationResult::InvalidSyntax;
	}

	class FJsonRpcResponseWriter final : public TJsonStringWriter<TPrettyJsonPrintPolicy<UTF8CHAR>>
	{
	public:
		explicit FJsonRpcResponseWriter(FUtf8String& Output) : TJsonStringWriter(&Output, 0) {}

	private:
		void WriteStringValue(FStringView String) override
		{
			// Convert the whole string before the JSON writer can split a UTF-16 surrogate pair.
			const auto Encoded = StringCast<UTF8CHAR>(String.GetData(), String.Len());
			TJsonStringWriter::WriteStringValue(FUtf8StringView(Encoded.Get(), Encoded.Length()));
		}

		void WriteStringValue(const FString& String) override
		{
			WriteStringValue(FStringView(String));
		}
	};

	TUniquePtr<FHttpServerResponse> CreateJsonRpcErrorResponse(const TSharedPtr<FJsonValue>& RequestId, int32 ErrorCode, const FString& ErrorMessage, EHttpServerResponseCodes ResponseCode, const TSharedPtr<FJsonObject>& ErrorData)
	{
		FJsonDomBuilder::FObject ErrorObject;
		ErrorObject.Set(TEXT("code"), ErrorCode);
		ErrorObject.Set(TEXT("message"), ErrorMessage);
		if (ErrorData.IsValid())
		{
			ErrorObject.Set(TEXT("data"), ErrorData);
		}

		FUtf8String ResponseStr;
		const TSharedRef<TJsonWriter<UTF8CHAR>> Writer = MakeShared<FJsonRpcResponseWriter>(ResponseStr);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("jsonrpc"), JsonRpcVersion);
		if (RequestId.IsValid()) { FJsonSerializer::Serialize(RequestId, TEXT("id"), Writer, false); }
		FJsonSerializer::Serialize(ErrorObject.AsJsonValue(), TEXT("error"), Writer, false);
		Writer->WriteObjectEnd();
		Writer->Close();

		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(MoveTemp(ResponseStr), TEXT("application/json"));
		Response->Code = ResponseCode;
		return Response;
	}


	TSharedPtr<FJsonValue> AddProtocolFieldsToResult(const TSharedPtr<FJsonValue>& Result, EProtocolVersion Version, const FString& Method, FJsonStringBudget* TaskStringBudget)
	{
		const TSharedPtr<FJsonObject>* ResultObject = nullptr;
		// The list handlers validate each descriptor before adding it to the page.
		const bool bIsDescriptorPage = Method.Equals(Methods::ToolsList, ESearchCase::CaseSensitive) || Method.Equals(Methods::ResourcesList, ESearchCase::CaseSensitive);
		// Retained task results have their own limits, including one level for the tool result wrapper.
		const bool bRetainsTaskResult = TaskStringBudget != nullptr;
		const int32 MaximumResultDepth = bRetainsTaskResult ? MaximumJsonContainerDepth + 1 : MAX_int32;
		const int32 MaximumResultValues = bRetainsTaskResult ? MaximumJsonValueCount : MAX_int32;
		if (!Result.IsValid() || !Result->TryGetObject(ResultObject) || !ResultObject->IsValid() || (!bIsDescriptorPage && !IsJsonObjectSerializable(*ResultObject, MaximumResultDepth, TaskStringBudget, MaximumResultValues)))
		{
			return nullptr;
		}
		switch (Version)
		{
			case EProtocolVersion::Version2024_11_05:
			case EProtocolVersion::Version2025_06_18:
			case EProtocolVersion::Version2025_11_25:
			case EProtocolVersion::Version2026_07_28:
				break;
			default:
				return nullptr;
		}
		if (!AreResultFieldsValid(**ResultObject, Version, Method))
		{
			return nullptr;
		}
		const bool bIsInitialization = Method.Equals(Methods::Initialize, ESearchCase::CaseSensitive);
		if (Version != EProtocolVersion::Version2026_07_28 && !bIsInitialization)
		{
			return Result;
		}

		// Tool-owned results can be reused by other invocations, including legacy requests.
		TSharedRef<FJsonObject> CompletedResult = MakeShared<FJsonObject>();
		CompletedResult->Values = (*ResultObject)->Values;
		TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
		const TSharedPtr<FJsonObject>* MetadataObject = nullptr;
		if ((*ResultObject)->TryGetObjectField(TEXT("_meta"), MetadataObject))
		{
			Metadata->Values = (*MetadataObject)->Values;
		}

		if (bIsInitialization || Method.Equals(Methods::ServerDiscover, ESearchCase::CaseSensitive))
		{
			const FEngineVersion& EngineVersion = FEngineVersion::Current();
			TSharedRef<FJsonObject> Instance = MakeShared<FJsonObject>();
			Instance->SetStringField(TEXT("instanceId"), FApp::GetInstanceId().ToString(EGuidFormats::DigitsWithHyphensLower));
			Instance->SetNumberField(TEXT("processId"), FPlatformProcess::GetCurrentProcessId());
			Instance->SetStringField(TEXT("engineVersion"), EngineVersion.ToString(EVersionComponent::Changelist));
			Instance->SetStringField(TEXT("engineBranch"), EngineVersion.GetBranch());
			Instance->SetNumberField(TEXT("engineChangelist"), EngineVersion.GetChangelist());
			Instance->SetStringField(TEXT("projectName"), FApp::GetProjectName());
			Instance->SetStringField(TEXT("engineDirectory"), FPaths::ConvertRelativePathToFull(FPaths::EngineDir()));
			Instance->SetStringField(TEXT("projectDirectory"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
			if (FPaths::IsProjectFilePathSet())
			{
				Instance->SetStringField(TEXT("projectFile"), FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()));
			}
			FString PerforceClient;
			if (!FParse::Value(FCommandLine::Get(), TEXT("P4Client="), PerforceClient))
			{
				PerforceClient = FPlatformMisc::GetEnvironmentVariable(TEXT("P4CLIENT"));
			}
			if (!PerforceClient.IsEmpty())
			{
				Instance->SetStringField(TEXT("perforceClient"), PerforceClient);
			}
			Metadata->SetObjectField(TEXT("com.epicgames.unrealengine/instance"), Instance);
		}
		CompletedResult->SetObjectField(TEXT("_meta"), Metadata);
		if (Version != EProtocolVersion::Version2026_07_28)
		{
			return MakeShared<FJsonValueObject>(CompletedResult);
		}

		TSharedRef<FJsonObject> ServerInfo = MakeShared<FJsonObject>();
		ServerInfo->SetStringField(TEXT("name"), DefaultServerName);
		ServerInfo->SetStringField(TEXT("version"), FEngineVersion::Current().ToString(EVersionComponent::Changelist));
		Metadata->SetObjectField(TEXT("io.modelcontextprotocol/serverInfo"), ServerInfo);
		CompletedResult->SetStringField(TEXT("resultType"), TEXT("complete"));

		if (Method.Equals(Methods::ServerDiscover, ESearchCase::CaseSensitive) || Method.Equals(Methods::ToolsList, ESearchCase::CaseSensitive) || Method.Equals(Methods::ResourcesList, ESearchCase::CaseSensitive) || Method.Equals(Methods::ResourcesRead, ESearchCase::CaseSensitive))
		{
			CompletedResult->SetNumberField(TEXT("ttlMs"), 0);
			CompletedResult->SetStringField(TEXT("cacheScope"), TEXT("private"));
		}

		return MakeShared<FJsonValueObject>(CompletedResult);
	}

	bool HasClientTaskCapability(const TSharedPtr<FJsonObject>& Params)
	{
		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		const TSharedPtr<FJsonObject>* Capabilities = nullptr;
		const TSharedPtr<FJsonObject>* Extensions = nullptr;
		return Params.IsValid() && Params->TryGetObjectField(TEXT("_meta"), Metadata) && (*Metadata)->TryGetObjectField(ClientCapabilitiesMetadata, Capabilities) && (*Capabilities)->TryGetObjectField(TEXT("extensions"), Extensions) && (*Extensions)->HasTypedField<EJson::Object>(TEXT("io.modelcontextprotocol/tasks"));
	}

	TUniquePtr<FHttpServerResponse> CreateMissingTaskCapabilityResponse(const TSharedPtr<FJsonValue>& RequestId)
	{
		auto Extensions = MakeShared<FJsonObject>();
		Extensions->SetObjectField(TEXT("io.modelcontextprotocol/tasks"), MakeShared<FJsonObject>());
		auto Capabilities = MakeShared<FJsonObject>();
		Capabilities->SetObjectField(TEXT("extensions"), Extensions);
		auto Data = MakeShared<FJsonObject>();
		Data->SetObjectField(TEXT("requiredCapabilities"), Capabilities);
		UE_LOGF(LogModelContextProtocol, Verbose, "Refused task request: missing io.modelcontextprotocol/tasks client capability");
		return CreateJsonRpcErrorResponse(RequestId, -32021, TEXT("Missing required client capability"), EHttpServerResponseCodes::BadRequest, Data);
	}

	TUniquePtr<FHttpServerResponse> CreateJsonRpcTaskResultResponse(const TSharedPtr<FJsonValue>& RequestId, const TSharedRef<FJsonObject>& Task)
	{
		const auto MetadataResult = AddProtocolFieldsToResult(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), EProtocolVersion::Version2026_07_28, Methods::TasksGet);
		auto Result = MakeShared<FJsonObject>();
		Result->Values = Task->Values;
		Result->SetObjectField(TEXT("_meta"), MetadataResult->AsObject()->GetObjectField(TEXT("_meta")));
		Result->SetStringField(TEXT("resultType"), TEXT("task"));
		auto Response = MakeShared<FJsonObject>();
		Response->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
		Response->SetField(TEXT("id"), RequestId);
		Response->SetObjectField(TEXT("result"), Result);
		FUtf8String Serialized;
		const auto Writer = TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(Response, Writer);
		return FHttpServerResponse::Create(MoveTemp(Serialized), TEXT("application/json"));
	}

	TUniquePtr<FHttpServerResponse> CreateJsonRpcResultResponse(const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonValue>& Result, EProtocolVersion Version, const FString& Method, const FString* SessionId)
	{
		const TSharedPtr<FJsonValue> CompletedResult = AddProtocolFieldsToResult(Result, Version, Method);
		if (!CompletedResult.IsValid())
		{
			return CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Invalid MCP result object"), EHttpServerResponseCodes::ServerError);
		}

		if (!ensureMsgf(RequestId.IsValid(), TEXT("JSON-RPC responses *MUST* have a valid request id. Requests without an id must be treated as notifications and should not be replied to.")))
		{
			return CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Replying to request with unknown RequestId"));
		}

		FUtf8String ResponseStr;
		const TSharedRef<TJsonWriter<UTF8CHAR>> Writer = MakeShared<FJsonRpcResponseWriter>(ResponseStr);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("jsonrpc"), JsonRpcVersion);
		FJsonSerializer::Serialize(RequestId, TEXT("id"), Writer, false);
		FJsonSerializer::Serialize(CompletedResult, TEXT("result"), Writer, false);
		Writer->WriteObjectEnd();
		Writer->Close();

		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(MoveTemp(ResponseStr), TEXT("application/json"));
		switch (Version)
		{
			case EProtocolVersion::Version2024_11_05:
			case EProtocolVersion::Version2025_06_18:
			case EProtocolVersion::Version2025_11_25:
				if (SessionId)
				{
					Response->Headers.Add(McpSessionIdHeader, {*SessionId});
				}
				break;
			case EProtocolVersion::Version2026_07_28:
				break;
		}
		return Response;
	}

	bool UsesRequestMetadata(const FHttpServerRequest& Request, const FString& Method, const TSharedPtr<FJsonObject>& Metadata)
	{
		if ((Metadata.IsValid() && (Metadata->HasField(ProtocolVersionMetadata) || Metadata->HasField(ClientCapabilitiesMetadata) || Metadata->HasField(ClientInfoMetadata) || Metadata->HasField(LogLevelMetadata))) || Request.Headers.Contains(McpMethodHeader) || Request.Headers.Contains(McpNameHeader) || Method.Equals(Methods::ServerDiscover, ESearchCase::CaseSensitive) || Method.Equals(Methods::SubscriptionsListen, ESearchCase::CaseSensitive))
		{
			return true;
		}
		if (const TArray<FString>* Versions = Request.Headers.Find(McpProtocolVersionHeader))
		{
			for (const FString& Version : *Versions)
			{
				bool bUsesInitialization = false;
				for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
				{
					if (Entry.Selection == EProtocolVersionSelection::Initialization && Version.Equals(Entry.Identifier, ESearchCase::CaseSensitive))
					{
						bUsesInitialization = true;
						break;
					}
				}
				if (!bUsesInitialization)
				{
					return true;
				}
			}
		}
		return false;
	}

	TSharedPtr<FJsonValue> GetUnknownRequestIdForError(const FHttpServerRequest& Request, const TSharedPtr<FJsonObject>& RequestBodyObject)
	{
		FString Method;
		TSharedPtr<FJsonObject> Metadata;
		if (RequestBodyObject.IsValid())
		{
			RequestBodyObject->TryGetStringField(TEXT("method"), Method);
			const TSharedPtr<FJsonObject>* Params = nullptr;
			if (RequestBodyObject->TryGetObjectField(TEXT("params"), Params) && Params && Params->IsValid())
			{
				const TSharedPtr<FJsonObject>* MetadataObject = nullptr;
				if ((*Params)->TryGetObjectField(TEXT("_meta"), MetadataObject) && MetadataObject)
				{
					Metadata = *MetadataObject;
				}
			}
		}
		if (UsesRequestMetadata(Request, Method, Metadata))
		{
			return nullptr;
		}
		return MakeShared<FJsonValueNull>();
	}

	bool TryGetHeaderValue(const FHttpServerRequest& Request, const TCHAR* HeaderName, FString& OutValue)
	{
		const TArray<FString>* Values = Request.Headers.Find(HeaderName);
		if (!Values || Values->Num() != 1)
		{
			return false;
		}
		const FString& Value = (*Values)[0];
		for (const TCHAR Character : Value)
		{
			if ((Character < 0x20 && Character != TEXT('\t')) || Character > 0x7e)
			{
				return false;
			}
		}
		if (Value != Value.TrimStartAndEnd())
		{
			return false;
		}
		if ((FCString::Strcmp(HeaderName, McpNameHeader) == 0 || FStringView(HeaderName).StartsWith(TEXT("Mcp-Param-"), ESearchCase::IgnoreCase)) && Value.StartsWith(TEXT("=?base64?"), ESearchCase::CaseSensitive) && Value.EndsWith(TEXT("?="), ESearchCase::CaseSensitive))
		{
			if (Value.Len() < 11)
			{
				return false;
			}
			const FString EncodedValue = Value.Mid(9, Value.Len() - 11);
			TArray<uint8> DecodedValue;
			if (!FBase64::Decode(EncodedValue, DecodedValue) || !FBase64::Encode(DecodedValue).Equals(EncodedValue, ESearchCase::CaseSensitive))
			{
				return false;
			}
			OutValue = DecodedValue.IsEmpty() ? FString() : FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(DecodedValue.GetData()), DecodedValue.Num()));
			// A byte-exact round trip rejects invalid UTF-8 rather than accepting replacement characters.
			const FTCHARToUTF8 EncodedValueCheck(*OutValue, OutValue.Len());
			return DecodedValue.Num() == EncodedValueCheck.Length() && (DecodedValue.IsEmpty() || FMemory::Memcmp(DecodedValue.GetData(), EncodedValueCheck.Get(), DecodedValue.Num()) == 0);
		}
		OutValue = Value;
		return true;
	}

	bool DoesHeaderMatch(const FHttpServerRequest& Request, const TCHAR* HeaderName, const FString& BodyValue)
	{
		FString HeaderValue;
		return TryGetHeaderValue(Request, HeaderName, HeaderValue) && HeaderValue.Len() == BodyValue.Len() && (HeaderValue.IsEmpty() || FMemory::Memcmp(*HeaderValue, *BodyValue, SIZE_T(HeaderValue.Len()) * sizeof(TCHAR)) == 0);
	}

	bool DoParameterHeadersMatch(const FHttpServerRequest& Request, const TSharedPtr<FJsonObject>& InputSchema, const TSharedPtr<FJsonObject>& Arguments)
	{
		// Reject invalid annotations so one malformed property cannot disable header checks for the entire tool.
		if (!IsParameterHeaderSchemaValid(InputSchema)) { return false; }
		TArray<TPair<TSharedPtr<FJsonObject>, TSharedPtr<FJsonObject>>> Pending = {{InputSchema, Arguments}};
		TSet<TPair<const FJsonObject*, const FJsonObject*>> Visited;
		while (!Pending.IsEmpty())
		{
			const TPair<TSharedPtr<FJsonObject>, TSharedPtr<FJsonObject>> Node = Pending.Pop(EAllowShrinking::No);
			const TPair<const FJsonObject*, const FJsonObject*> Identity(Node.Key.Get(), Node.Value.Get());
			if (!Node.Key.IsValid() || Visited.Contains(Identity)) { continue; }
			Visited.Add(Identity);
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (!Node.Key->TryGetObjectField(TEXT("properties"), Properties) || !Properties->IsValid()) { continue; }
			for (const auto& Property : (*Properties)->Values)
			{
				if (!Property.Value.IsValid() || Property.Value->Type != EJson::Object) { continue; }
				const TSharedPtr<FJsonObject> Schema = Property.Value->AsObject();
				if (!Schema.IsValid()) { continue; }
				const TSharedPtr<FJsonValue> Value = Node.Value.IsValid() ? Node.Value->TryGetField(Property.Key) : nullptr;
				if (Schema->HasField(TEXT("x-mcp-header")))
				{
					FString Name;
					if (!Schema->TryGetStringField(TEXT("x-mcp-header"), Name) || Name.IsEmpty()) { return false; }
					const FString HeaderName = TEXT("Mcp-Param-") + Name;
					if (!Value.IsValid() || Value->Type == EJson::Null)
					{
						if (Request.Headers.Contains(HeaderName)) { return false; }
					}
					else if (Value->Type == EJson::String)
					{
						if (!DoesHeaderMatch(Request, *HeaderName, Value->AsString())) { return false; }
					}
					else if (Value->Type == EJson::Boolean)
					{
						if (!DoesHeaderMatch(Request, *HeaderName, Value->AsBool() ? TEXT("true") : TEXT("false"))) { return false; }
					}
					else if (Value->Type == EJson::Number)
					{
						FString BodyNumber;
						if (Value->PreferStringRepresentation())
						{
							BodyNumber = Value->AsString();
						}
						else
						{
							const double Number = Value->AsNumber();
							if (!FMath::IsFinite(Number) || FMath::TruncToDouble(Number) != Number) { return false; }
							BodyNumber = FString::Printf(TEXT("%.0f"), Number);
						}
						FString HeaderValue;
						FString HeaderKey;
						FString BodyKey;
						if (!TryGetHeaderValue(Request, *HeaderName, HeaderValue) || !TryGetIntegerKey(HeaderValue, HeaderKey) || !TryGetIntegerKey(BodyNumber, BodyKey)) { return false; }
						const double BodyInteger = FCString::Atod(*BodyNumber);
						if (!FMath::IsFinite(BodyInteger) || BodyInteger < -9007199254740991.0 || BodyInteger > 9007199254740991.0 || HeaderKey != BodyKey) { return false; }
					}
					else
					{
						return false;
					}
				}
				Pending.Emplace(Schema, Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr);
			}
		}
		return true;
	}

	bool GetSessionIdFromRequestHeaders(const FHttpServerRequest& Request, FString& OutSessionId)
	{
		if (const TArray<FString>* McpSessionIdHeaders = Request.Headers.Find(McpSessionIdHeader))
		{
			if (McpSessionIdHeaders->Num() != 1) { return false; }
			OutSessionId = (*McpSessionIdHeaders)[0];
			return true;
		}
		return false;
	}

	FUtf8String FormatSSEMessage(const FUtf8String& Message)
	{
		return UTF8TEXT("event: message\r\ndata: ") + Message + UTF8TEXT("\r\n\r\n");
	}

	// Splits a field value at each delimiter outside a quoted string (RFC 9110 section 5.6.4), dropping empty members.
	TArray<FStringView> SplitOutsideQuotedStrings(FStringView FieldValue, TCHAR Delimiter)
	{
		TArray<FStringView> Members;
		const auto AddMember = [&Members](FStringView Member)
		{
			Member = Member.TrimStartAndEnd();
			if (!Member.IsEmpty())
			{
				Members.Add(Member);
			}
		};
		int32 MemberStart = 0;
		bool bInQuotedString = false;
		bool bEscaped = false;
		for (int32 Index = 0; Index < FieldValue.Len(); ++Index)
		{
			const TCHAR Character = FieldValue[Index];
			if (bEscaped)
			{
				bEscaped = false;
			}
			else if (bInQuotedString && Character == TEXT('\\'))
			{
				bEscaped = true;
			}
			else if (Character == TEXT('"'))
			{
				bInQuotedString = !bInQuotedString;
			}
			else if (!bInQuotedString && Character == Delimiter)
			{
				AddMember(FieldValue.Mid(MemberStart, Index - MemberStart));
				MemberStart = Index + 1;
			}
		}
		AddMember(FieldValue.RightChop(MemberStart));
		return Members;
	}

	// Returns a parameter value without its quotes and quoted-pair escapes (RFC 9110 section 5.6.4).
	FString UnquoteParameterValue(FStringView Value)
	{
		if (Value.Len() < 2 || Value[0] != TEXT('"') || Value[Value.Len() - 1] != TEXT('"'))
		{
			return FString(Value);
		}
		FString Unquoted;
		for (int32 Index = 1; Index < Value.Len() - 1; ++Index)
		{
			if (Value[Index] == TEXT('\\') && Index + 1 < Value.Len() - 1)
			{
				++Index;
			}
			Unquoted.AppendChar(Value[Index]);
		}
		return Unquoted;
	}

	bool AcceptsEventStream(const FHttpServerRequest& Request)
	{
		// Only an explicit text/event-stream counts: MCP clients list it, and `*/*` clients may not parse a stream.
		// The stream is sent as `text/event-stream;charset=utf-8`, so the most specific range that matches it decides (RFC 9110 section 12.5.1).
		int32 MatchedParameterCount = INDEX_NONE;
		bool bAccepted = false;
		if (const TArray<FString>* AcceptHeaders = Request.Headers.Find(TEXT("Accept")))
		{
			for (const FString& AcceptHeader : *AcceptHeaders)
			{
				for (const FStringView MediaRange : SplitOutsideQuotedStrings(AcceptHeader, TEXT(',')))
				{
					const TArray<FStringView> Parts = SplitOutsideQuotedStrings(MediaRange, TEXT(';'));
					if (Parts.IsEmpty() || !Parts[0].Equals(ContentTypeEventStream, ESearchCase::IgnoreCase))
					{
						continue;
					}
					bool bMatches = true;
					int32 ParameterCount = 0;
					double Weight = 1.0;
					for (int32 PartIndex = 1; PartIndex < Parts.Num(); ++PartIndex)
					{
						int32 EqualsIndex = INDEX_NONE;
						const bool bHasValue = Parts[PartIndex].FindChar(TEXT('='), EqualsIndex);
						const FStringView Name = bHasValue ? Parts[PartIndex].Left(EqualsIndex).TrimEnd() : Parts[PartIndex];
						const FStringView Value = bHasValue ? Parts[PartIndex].RightChop(EqualsIndex + 1).TrimStart() : FStringView();
						// RFC 9110 section 12.4.2: the weight ends the media range's parameters, and a zero weight means "not acceptable".
						if (Name.Equals(TEXT("q"), ESearchCase::IgnoreCase))
						{
							Weight = FCString::Atod(*FString(Value));
							break;
						}
						++ParameterCount;
						bMatches &= Name.Equals(TEXT("charset"), ESearchCase::IgnoreCase) && UnquoteParameterValue(Value).Equals(TEXT("utf-8"), ESearchCase::IgnoreCase);
					}
					if (bMatches && ParameterCount > MatchedParameterCount)
					{
						MatchedParameterCount = ParameterCount;
						bAccepted = Weight > 0.0;
					}
				}
			}
		}
		return bAccepted;
	}

	FHttpResultCallback CreateEventStreamWriter(const TSharedRef<TQueue<TArray<uint8>, EQueueMode::Spsc>>& StreamingBodyQueue, const TSharedRef<TAtomic<bool>>& StreamingBodyComplete)
	{
		// The response-owned queue keeps later events on the existing streaming writer.
		return [StreamingBodyQueue, StreamingBodyComplete](TUniquePtr<FHttpServerResponse>&& Response)
		{
			if (!Response.IsValid() || StreamingBodyComplete->Load(EMemoryOrder::Relaxed))
			{
				return;
			}
			if (!Response->Body.IsEmpty())
			{
				StreamingBodyQueue->Enqueue(MoveTemp(Response->Body));
			}
			// The frame builders mark the last write of a stream by leaving `HasAdditionalWrites` clear.
			if (!EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::HasAdditionalWrites))
			{
				StreamingBodyComplete->Store(true);
			}
		};
	}

	TUniquePtr<FHttpServerResponse> CreateJsonRpcNoContentResponse()
	{
		// notifications/cancelled must complete the awaiting POST even though the spec forbids a response for the cancelled id.
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		return Response;
	}

	TUniquePtr<FHttpServerResponse> CreateEmptySSETerminator()
	{
		// The streaming counterpart: a final bodyless chunk closes the stream without a JSON-RPC message.
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FUtf8String(), UE::ModelContextProtocol::ContentTypeEventStream);
		EnumAddFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite);
		return Response;
	}

	TUniquePtr<FHttpServerResponse> CreateJsonRpcErrorSSEFrame(const TSharedPtr<FJsonValue>& RequestId, int32 ErrorCode, const FString& ErrorMessage)
	{
		FJsonDomBuilder::FObject ErrorObject;
		ErrorObject.Set(TEXT("code"), ErrorCode);
		ErrorObject.Set(TEXT("message"), ErrorMessage);

		FJsonDomBuilder::FObject ResponseObject;
		ResponseObject.Set(TEXT("jsonrpc"), UE::ModelContextProtocol::JsonRpcVersion);
		if (RequestId.IsValid())
		{
			ResponseObject.Set(TEXT("id"), RequestId);
		}
		ResponseObject.Set(TEXT("error"), ErrorObject);

		FUtf8String ResponseStr;
		TSharedRef<TJsonWriter<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>> JsonWriter = TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&ResponseStr);
		FJsonSerializer::Serialize(ResponseObject.AsJsonObject(), JsonWriter);

		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FormatSSEMessage(ResponseStr), UE::ModelContextProtocol::ContentTypeEventStream);
		// Leaving HasAdditionalWrites clear marks this frame as the stream's last, so the event-stream writer completes the body queue.
		EnumAddFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite);
		return Response;
	}

	TUniquePtr<FHttpServerResponse> CreateJsonRpcProgressResponse(const TSharedRef<FJsonValue>& ProgressToken, int32 Progress)
	{
		FJsonDomBuilder::FObject ParamsObject;
		ParamsObject.Set(TEXT("progressToken"), ProgressToken);
		ParamsObject.Set(TEXT("progress"), Progress);

		FJsonDomBuilder::FObject ResponseObject;
		ResponseObject.Set(TEXT("jsonrpc"), UE::ModelContextProtocol::JsonRpcVersion);
		ResponseObject.Set(TEXT("method"), TEXT("notifications/progress"));
		ResponseObject.Set(TEXT("params"), ParamsObject);

		FUtf8String ResponseStr;
		TSharedRef<TJsonWriter<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>> JsonWriter = TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&ResponseStr);
		FJsonSerializer::Serialize(ResponseObject.AsJsonObject(), JsonWriter);

		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(UE::ModelContextProtocol::Private::FormatSSEMessage(ResponseStr), UE::ModelContextProtocol::ContentTypeEventStream);
		Response->Code = EHttpServerResponseCodes::Ok;
		EnumAddFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite);

		return Response;
	}

	TUniquePtr<FHttpServerResponse> CreateJsonRpcNotificationResponse(const FString& Method)
	{
		FJsonDomBuilder::FObject NotificationObject;
		NotificationObject.Set(TEXT("jsonrpc"), UE::ModelContextProtocol::JsonRpcVersion);
		NotificationObject.Set(TEXT("method"), Method);
		NotificationObject.Set(TEXT("params"), FJsonDomBuilder::FObject());

		FUtf8String ResponseStr;
		TSharedRef<TJsonWriter<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>> JsonWriter = TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&ResponseStr);
		FJsonSerializer::Serialize(NotificationObject.AsJsonObject(), JsonWriter);

		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(UE::ModelContextProtocol::Private::FormatSSEMessage(ResponseStr), UE::ModelContextProtocol::ContentTypeEventStream);
		Response->Code = EHttpServerResponseCodes::Ok;
		EnumAddFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite);

		return Response;
	}

	bool ApplyPagination(const TArray<TSharedPtr<FJsonValue>>& AllItems, const TSharedPtr<FJsonObject>& Params, FPaginationResult& OutResult, FString& OutError)
	{
		if (Params.IsValid() && Params->HasField(TEXT("cursor")) && !Params->HasTypedField<EJson::String>(TEXT("cursor")))
		{
			OutError = TEXT("Expected a string pagination cursor");
			return false;
		}
		const int32 PageSize = UE::ModelContextProtocol::PaginationPageSize;

		if (PageSize <= 0)
		{
			OutResult.Items = AllItems;
			return true;
		}

		int32 Offset = 0;

		if (Params.IsValid())
		{
			FString Cursor;
			if (Params->TryGetStringField(TEXT("cursor"), Cursor) && !Cursor.IsEmpty())
			{
				FString DecodedCursor;
				auto IsAllDigits = [](const FString& String)
				{
					for (TCHAR Character : String)
					{
						if (!FChar::IsDigit(Character))
						{
							return false;
						}
					}
					return true;
				};
				if (!FBase64::Decode(Cursor, DecodedCursor) || DecodedCursor.IsEmpty() || !IsAllDigits(DecodedCursor))
				{
					OutError = TEXT("Invalid pagination cursor");
					return false;
				}

				const int64 DecodedOffset = FCString::Atoi64(*DecodedCursor);
				if (DecodedOffset < 0 || DecodedOffset > MAX_int32)
				{
					OutError = TEXT("Invalid pagination cursor");
					return false;
				}
				Offset = static_cast<int32>(DecodedOffset);
			}
		}

		if (Offset > AllItems.Num())
		{
			Offset = AllItems.Num();
		}

		const int32 End = static_cast<int32>(FMath::Min(static_cast<int64>(Offset) + PageSize, static_cast<int64>(AllItems.Num())));

		OutResult.Items.Reserve(End - Offset);
		for (int32 Index = Offset; Index < End; ++Index)
		{
			OutResult.Items.Add(AllItems[Index]);
		}

		if (End < AllItems.Num())
		{
			OutResult.NextCursor = FBase64::Encode(FString::FromInt(End));
		}

		return true;
	}
}
