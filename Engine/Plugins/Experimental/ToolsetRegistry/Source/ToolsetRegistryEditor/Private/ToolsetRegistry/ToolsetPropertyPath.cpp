// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetPropertyPath.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Char.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringOutputDevice.h"
#include "ToolsetRegistry/ToolsetErrorReporting.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/ToolsetPropertyListing.h"
#include "UObject/Object.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/UnrealType.h"

namespace UE::ToolsetRegistry::Internal::PropertyPath
{
	namespace
	{
		/**
		 * True when Body is exactly one quote-delimited string: starts and ends with '"', with no
		 * unescaped '"' in between. The multi-key listing form ["A", "B"] also starts and ends with
		 * '"' but carries an unescaped '"' before its final character, so it does not qualify.
		 */
		bool IsQuotedKeyBody(const FString& Body)
		{
			if (Body.Len() < 2 || !Body.StartsWith(TEXT("\"")) || !Body.EndsWith(TEXT("\"")))
			{
				return false;
			}
			bool bEscaped = false;
			for (int32 Index = 1; Index < Body.Len() - 1; ++Index)
			{
				if (bEscaped)
				{
					bEscaped = false;
				}
				else if (Body[Index] == TEXT('\\'))
				{
					bEscaped = true;
				}
				else if (Body[Index] == TEXT('"'))
				{
					return false;
				}
			}
			return true;
		}

		/**
		 * Recognizes the bracket forms only a listing emits, so a caller who pasted a listing line gets
		 * told which form they pasted rather than a generic parse failure. Returns an empty string when
		 * Body is not one of them. A quoted key is never one of these forms even if its content contains
		 * ".." or "," (e.g. a legal TMap<FString, ...> key "a,b"), so it is exempted up front.
		 */
		FString DiagnoseListingBracket(const FString& Body)
		{
			if (Body.IsEmpty())
			{
				return TEXT("the container is empty, so no element can be addressed");
			}
			if (Body == TEXT("?"))
			{
				return TEXT("occupancy there was unknown because no instance reached that position; "
					"list an object rather than a class, and subscript any container above it, "
					"then supply an index or key");
			}
			if (IsQuotedKeyBody(Body))
			{
				return FString();
			}
			if (Body.Contains(TEXT("..")))
			{
				return FString::Printf(
					TEXT("'%s' is the range of legal indices from a listing; supply one index from it"),
					*Body);
			}
			if (Body.Contains(TEXT(",")))
			{
				return TEXT("that is the map's key list from a listing; supply one key from it");
			}
			return FString();
		}

		/** True when every character of Body is a decimal digit and Body is non-empty. */
		bool IsDigitsOnly(const FString& Body)
		{
			if (Body.IsEmpty())
			{
				return false;
			}
			for (const TCHAR Char : Body)
			{
				if (!FChar::IsDigit(Char))
				{
					return false;
				}
			}
			return true;
		}

		/** Parses one bracket body into Segment. Body excludes the brackets themselves. */
		TValueOrError<void, FString> ParseSubscript(const FString& Body, FSegment& Segment)
		{
			if (const FString Listing = DiagnoseListingBracket(Body); !Listing.IsEmpty())
			{
				return MakeError(Listing);
			}

			if (Body.StartsWith(TEXT("\"")))
			{
				if (Body.Len() < 2 || !Body.EndsWith(TEXT("\"")))
				{
					return MakeError(FString::Printf(TEXT("unterminated quoted key '%s'"), *Body));
				}
				Segment.Subscript = ESubscriptKind::Key;
				Segment.Key = Body.Mid(1, Body.Len() - 2).Replace(TEXT("\\\""), TEXT("\""))
					.Replace(TEXT("\\\\"), TEXT("\\"));
				return MakeValue();
			}

			// Digits-only, not IsNumeric(): IsNumeric() accepts "1.5", and Atoi("1.5") silently
			// truncates to 1 rather than rejecting the malformed subscript.
			if (IsDigitsOnly(Body))
			{
				Segment.Subscript = ESubscriptKind::Index;
				Segment.Index = FCString::Atoi(*Body);
				return MakeValue();
			}

			if (Body.StartsWith(TEXT("-")) && IsDigitsOnly(Body.Mid(1)))
			{
				return MakeError(FString::Printf(TEXT("negative index '%s'"), *Body));
			}

			if (IsBareKey(Body))
			{
				Segment.Subscript = ESubscriptKind::Key;
				Segment.Key = Body;
				return MakeValue();
			}

			return MakeError(FString::Printf(
				TEXT("'%s' is neither an index nor a key; quote a key that is not a bare identifier"),
				*Body));
		}

		// Out-of-range message shared by dynamic and static arrays. Reads have no alternative to
		// offer; a write can additionally grow a dynamic array by setting the whole property.
		FString DescribeIndexOutOfRange(int32 Index, int32 Num, bool bForWrite)
		{
			if (Num == 0)
			{
				return TEXT("the container is empty; there is no legal index");
			}
			FString Message = FString::Printf(
				TEXT("index %d is out of range; legal indices are 0..%d"), Index, Num - 1);
			if (bForWrite)
			{
				Message += TEXT("; set the whole property to grow it");
			}
			return Message;
		}

		// Parses KeyText into KeyProp-typed scratch memory and looks it up via
		// FScriptMapHelper::FindMapIndexWithKey. Returns the found sparse (internal) index; callers
		// that need the logical index convert via FScriptMapHelper::FindLogicalIndex.
		TValueOrError<int32, FString> FindMapElementIndex(
			const FMapProperty* MapProp, const void* MapMemory, const FString& KeyText)
		{
			FProperty* KeyProp = MapProp->KeyProp;
			const int32 Size = KeyProp->GetElementSize() * KeyProp->ArrayDim;
			const int32 Alignment = KeyProp->GetMinAlignment();
			void* KeyMemory = FMemory::Malloc(FMath::Max(Size, 1), FMath::Max(Alignment, 1));
			KeyProp->InitializeValue(KeyMemory);
			ON_SCOPE_EXIT
			{
				KeyProp->DestroyValue(KeyMemory);
				FMemory::Free(KeyMemory);
			};

			FStringOutputDevice ImportError;
			const bool bParsed =
				KeyProp->ImportText_Direct(*KeyText, KeyMemory, nullptr, PPF_None, &ImportError) != nullptr
				&& ImportError.IsEmpty();
			if (!bParsed)
			{
				return MakeError(FString::Printf(
					TEXT("'%s' is not a valid %s key"), *KeyText, *KeyProp->GetCPPType()));
			}

			FScriptMapHelper Helper(MapProp, MapMemory);
			const int32 FoundIndex = Helper.FindMapIndexWithKey(KeyMemory);
			if (FoundIndex == INDEX_NONE)
			{
				TArray<FString> Keys;
				for (FScriptMapHelper::FIterator It(Helper); It; ++It)
				{
					FString ThisKey;
					KeyProp->ExportTextItem_Direct(ThisKey, Helper.GetKeyPtr(It), nullptr, nullptr, PPF_None);
					Keys.Add(MoveTemp(ThisKey));
				}
				return MakeError(FString::Printf(
					TEXT("no key '%s' in map '%s'; keys are: %s"), *KeyText, *MapProp->GetName(),
					*FStringSimilaritySummarizer(KeyText).Summarize(Keys, FString())));
			}
			return MakeValue(FoundIndex);
		}

		/**
		 * Turns ApplySubscript's structural failure into ResolveOnObject's message text. A resolve
		 * error names the segment and its actual type; Listing's caller renders its own wording for
		 * the same failure kinds via RenderSubscriptErrorForListing.
		 */
		FString RenderSubscriptErrorForResolve(
			const FSubscriptError& Error, const FSegment& Segment, const FProperty* Property, bool bForWrite)
		{
			switch (Error.Kind)
			{
			case ESubscriptFailure::IndexOutOfRange:
				// A fixed-size C-array can never be grown by setting the whole property, so the
				// write-only "grow it" suffix never applies to a static-array index.
				return DescribeIndexOutOfRange(Segment.Index, Error.Num, Error.bStaticArray ? false : bForWrite);
			case ESubscriptFailure::SetIsNotIndexable:
				return TEXT("sets are not indexable; read or write the whole set");
			case ESubscriptFailure::NotKeyable:
				return FString::Printf(TEXT("'%s' is a %s and does not support key access"),
					*Segment.Name, *Property->GetCPPType());
			case ESubscriptFailure::MapKeyError:
				return Error.Detail;
			case ESubscriptFailure::NotIndexable:
			case ESubscriptFailure::NoInstance:
			default:
				// NoInstance cannot occur here: ResolveOnObject always passes a live object's memory,
				// never a type-only listing's null container.
				return FString::Printf(TEXT("'%s' is a %s and does not support index access"),
					*Segment.Name, *Property->GetCPPType());
			}
		}

		/**
		 * Finds the key in OriginalKeys that collides with Key along the same dotted chain, whether it
		 * is the ancestor or the descendant - either may be the one being processed. Reporting a
		 * segment prefix instead risks naming an intermediate object this pass synthesised rather than
		 * a key the caller wrote.
		 */
		FString FindDottedCollisionPartner(const FString& Key, const TArray<FString>& OriginalKeys)
		{
			for (const FString& Candidate : OriginalKeys)
			{
				if (Candidate == Key)
				{
					continue;
				}
				if (Key.StartsWith(Candidate + TEXT(".")) || Candidate.StartsWith(Key + TEXT(".")))
				{
					return Candidate;
				}
			}
			return FString();
		}
	}

	TValueOrError<FSubscriptResult, FSubscriptError> ApplySubscript(
		const FSegment& Segment, const FProperty* Property, const void* Address)
	{
		if (Segment.Subscript == ESubscriptKind::None)
		{
			return MakeValue(FSubscriptResult{ Property, Address });
		}

		if (Segment.Subscript == ESubscriptKind::Index)
		{
			// Container before ArrayDim is unobservable: UHT rejects static arrays of containers, so
			// no property is ever both.
			if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
			{
				if (!Address)
				{
					return MakeError(FSubscriptError{ ESubscriptFailure::NoInstance });
				}
				FScriptArrayHelper Helper(ArrayProp, Address);
				if (!Helper.IsValidIndex(Segment.Index))
				{
					FSubscriptError Error;
					Error.Kind = ESubscriptFailure::IndexOutOfRange;
					Error.Num = Helper.Num();
					return MakeError(Error);
				}
				FSubscriptResult Result;
				Result.Property = ArrayProp->Inner;
				Result.Address = Helper.GetRawPtr(Segment.Index);
				Result.LogicalIndex = Segment.Index;
				return MakeValue(Result);
			}
			if (Property->ArrayDim > 1)
			{
				if (Segment.Index < 0 || Segment.Index >= Property->ArrayDim)
				{
					FSubscriptError Error;
					Error.Kind = ESubscriptFailure::IndexOutOfRange;
					Error.Num = Property->ArrayDim;
					Error.bStaticArray = true;
					return MakeError(Error);
				}
				FSubscriptResult Result;
				Result.Property = Property;
				Result.Address = Address
					? static_cast<const uint8*>(Address) + Segment.Index * Property->GetElementSize()
					: nullptr;
				Result.LogicalIndex = Segment.Index;
				Result.bStaticArrayElement = true;
				return MakeValue(Result);
			}
			if (Property->IsA<FSetProperty>())
			{
				return MakeError(FSubscriptError{ ESubscriptFailure::SetIsNotIndexable });
			}
			return MakeError(FSubscriptError{ ESubscriptFailure::NotIndexable });
		}

		// Checked rather than assumed: a kind added later must pick its own failure mode instead of
		// silently inheriting the map path below.
		if (Segment.Subscript != ESubscriptKind::Key)
		{
			return MakeError(FSubscriptError{ ESubscriptFailure::NotKeyable });
		}

		const FMapProperty* MapProp = CastField<FMapProperty>(Property);
		if (!MapProp)
		{
			return MakeError(FSubscriptError{ ESubscriptFailure::NotKeyable });
		}
		if (!Address)
		{
			return MakeError(FSubscriptError{ ESubscriptFailure::NoInstance });
		}
		TValueOrError<int32, FString> FoundIndex = FindMapElementIndex(MapProp, Address, Segment.Key);
		if (FoundIndex.HasError())
		{
			FSubscriptError Error;
			Error.Kind = ESubscriptFailure::MapKeyError;
			Error.Detail = FoundIndex.GetError();
			return MakeError(Error);
		}
		FScriptMapHelper Helper(MapProp, Address);
		FSubscriptResult Result;
		Result.Property = MapProp->ValueProp;
		Result.Address = Helper.GetValuePtr(FoundIndex.GetValue());
		Result.LogicalIndex = Helper.FindLogicalIndex(FoundIndex.GetValue());
		return MakeValue(Result);
	}

	bool IsBareKey(const FString& Key)
	{
		if (Key.IsEmpty())
		{
			return false;
		}
		if (!FChar::IsAlpha(Key[0]) && Key[0] != TEXT('_'))
		{
			return false;
		}
		for (const TCHAR Char : Key)
		{
			if (!FChar::IsAlnum(Char) && Char != TEXT('_'))
			{
				return false;
			}
		}
		return true;
	}

	TValueOrError<TArray<FSegment>, FString> Parse(const FString& Path)
	{
		if (Path.IsEmpty())
		{
			return MakeError(TEXT("empty path"));
		}

		TArray<FSegment> Segments;
		int32 Cursor = 0;
		while (Cursor < Path.Len())
		{
			FSegment Segment;

			// Name runs to the next '.' or '[' at this level. A quoted key can contain both, but
			// quotes only appear inside brackets, so the name scan never sees one.
			const int32 NameStart = Cursor;
			while (Cursor < Path.Len() && Path[Cursor] != TEXT('.') && Path[Cursor] != TEXT('['))
			{
				++Cursor;
			}
			Segment.Name = Path.Mid(NameStart, Cursor - NameStart);
			if (Segment.Name.IsEmpty())
			{
				return MakeError(FString::Printf(
					TEXT("empty property name at character %d of '%s'"), NameStart, *Path));
			}

			if (Cursor < Path.Len() && Path[Cursor] == TEXT('['))
			{
				const int32 BodyStart = ++Cursor;
				bool bInQuotes = false;
				while (Cursor < Path.Len() && (bInQuotes || Path[Cursor] != TEXT(']')))
				{
					if (Path[Cursor] == TEXT('\\') && bInQuotes)
					{
						++Cursor;
					}
					else if (Path[Cursor] == TEXT('"'))
					{
						bInQuotes = !bInQuotes;
					}
					++Cursor;
				}
				if (Cursor >= Path.Len())
				{
					return MakeError(FString::Printf(TEXT("unclosed '[' in '%s'"), *Path));
				}
				const FString Body = Path.Mid(BodyStart, Cursor - BodyStart).TrimStartAndEnd();
				++Cursor; // past ']'
				if (TValueOrError<void, FString> Sub = ParseSubscript(Body, Segment); Sub.HasError())
				{
					return MakeError(Sub.GetError());
				}
			}

			Segments.Add(MoveTemp(Segment));

			if (Cursor < Path.Len())
			{
				if (Path[Cursor] != TEXT('.'))
				{
					return MakeError(FString::Printf(
						TEXT("unexpected '%c' at character %d of '%s'"), Path[Cursor], Cursor, *Path));
				}
				++Cursor;
				if (Cursor >= Path.Len())
				{
					return MakeError(FString::Printf(TEXT("trailing '.' in '%s'"), *Path));
				}
			}
		}
		return MakeValue(MoveTemp(Segments));
	}

	FString Render(TArrayView<const FSegment> Segments)
	{
		TArray<FString> Parts;
		Parts.Reserve(Segments.Num());
		for (const FSegment& Segment : Segments)
		{
			switch (Segment.Subscript)
			{
			case ESubscriptKind::Index:
				Parts.Add(FString::Printf(TEXT("%s[%d]"), *Segment.Name, Segment.Index));
				break;
			case ESubscriptKind::Key:
				Parts.Add(FString::Printf(TEXT("%s[\"%s\"]"), *Segment.Name,
					*Segment.Key.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""))));
				break;
			default:
				Parts.Add(Segment.Name);
				break;
			}
		}
		return FString::Join(Parts, TEXT("."));
	}

	bool HasSubscript(const FString& Path)
	{
		return Path.Contains(TEXT("["));
	}

	TValueOrError<void, FString> DesugarDottedKeys(
		const TSharedRef<FJsonObject>& PropertiesJson, TArray<FString>& OutSubscriptedKeys,
		TMap<FString, FString>& OutDesugaredTopLevelKeys)
	{
		// Snapshot the keys up front: the loop below adds and removes fields on PropertiesJson as
		// it desugars each one, and mutating Values while range-for iterating it is undefined behavior.
		TArray<FString> Keys;
		Keys.Reserve(PropertiesJson->Values.Num());
		for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : PropertiesJson->Values)
		{
			Keys.Add(FString(Pair.Key.ToView()));
		}

		// Overlap is decided on canonical paths rather than the spellings the caller used, because
		// distinct text can address one element: Atoi reads "A[00]" as "A[0]", and a bare map key is
		// the same key quoted. Render rebuilds both from parsed segments, so either pair compares
		// equal. An unparseable key is left as written for the resolver to reject on its own terms.
		TArray<FString> Canonical;
		Canonical.Reserve(Keys.Num());
		for (const FString& Key : Keys)
		{
			TValueOrError<TArray<FSegment>, FString> Parsed = Parse(Key);
			Canonical.Add(Parsed.HasError() ? Key : Render(Parsed.GetValue()));
		}

		// True when Outer addresses Inner, or something that contains it: the same path, or a prefix
		// of it ending at a segment boundary. Both continuations enclose - "." opens a further
		// segment, "[" subscripts the leaf Outer writes whole - and requiring one of the two keeps
		// "Items[10].Name" from reading as inside "Items[1]". Compared case-insensitively to match
		// property resolution; FJsonObject's key map is case-insensitive too, so keys differing only
		// in case cannot both reach here, but the rule should not rest on that.
		auto Encloses = [](const FString& Outer, const FString& Inner)
		{
			if (Outer.Len() > Inner.Len() || !Inner.StartsWith(Outer, ESearchCase::IgnoreCase))
			{
				return false;
			}
			if (Outer.Len() == Inner.Len())
			{
				return true;
			}
			const TCHAR Next = Inner[Outer.Len()];
			return Next == TEXT('.') || Next == TEXT('[');
		};

		for (int32 KeyIndex = 0; KeyIndex < Keys.Num(); ++KeyIndex)
		{
			const FString& Key = Keys[KeyIndex];
			if (HasSubscript(Key))
			{
				// A subscripted key never merges into another the way a dotted one does - it becomes
				// its own write against one element. So any other key addressing that element, or
				// anything containing it, is a second write to the same memory, and which of the two
				// survives depends on an iteration order the caller does not control. Checked both
				// ways round because either key may be the enclosing one: "A[0]" contains
				// "A[0].B", and "StructProp" contains "StructProp.Items[0]".
				for (int32 OtherIndex = 0; OtherIndex < Keys.Num(); ++OtherIndex)
				{
					if (OtherIndex == KeyIndex)
					{
						continue;
					}
					if (Encloses(Canonical[OtherIndex], Canonical[KeyIndex]) ||
						Encloses(Canonical[KeyIndex], Canonical[OtherIndex]))
					{
						return MakeError(FString::Printf(
							TEXT("'%s' and '%s' address overlapping memory; supply only one"),
							*Keys[OtherIndex], *Key));
					}
				}
				OutSubscriptedKeys.Add(Key);
				continue;
			}
			if (!Key.Contains(TEXT(".")))
			{
				continue;
			}

			// A dotted key with no bracket needs only splitting, not the full grammar Parse
			// enforces (which also validates subscript bodies this path never sees).
			TArray<FString> Segments;
			Key.ParseIntoArray(Segments, TEXT("."), /*InCullEmpty=*/false);
			if (Segments.ContainsByPredicate([](const FString& Segment) { return Segment.IsEmpty(); }))
			{
				// e.g. "A..B" or a trailing dot: leave it as a flat key so the existing unknown-
				// top-level-key reporting names it, rather than silently dropping it here.
				continue;
			}

			const TSharedPtr<FJsonValue> Value = PropertiesJson->TryGetField(Key);
			PropertiesJson->RemoveField(Key);

			TSharedPtr<FJsonObject> Current = PropertiesJson;
			bool bCollided = false;
			for (int32 SegmentIndex = 0; SegmentIndex < Segments.Num() - 1 && !bCollided; ++SegmentIndex)
			{
				const FString& Segment = Segments[SegmentIndex];
				const TSharedPtr<FJsonObject>* ExistingObject = nullptr;
				if (Current->TryGetObjectField(Segment, ExistingObject))
				{
					Current = *ExistingObject;
				}
				else if (Current->HasField(Segment))
				{
					bCollided = true;
				}
				else
				{
					TSharedPtr<FJsonObject> NewObject = MakeShared<FJsonObject>();
					Current->SetObjectField(Segment, NewObject);
					Current = NewObject;
				}
			}
			if (!bCollided && Current->HasField(Segments.Last()))
			{
				bCollided = true;
			}

			if (bCollided)
			{
				// Segments[0] would name the top-level slot under contention, but for a 3+ segment key
				// that slot can be an intermediate object this pass itself created while desugaring a
				// different key - a name the caller never wrote. FindDottedCollisionPartner instead scans
				// the original (pre-desugar) key list for the other literal key actually in contention,
				// so the message always names two keys the caller supplied, never a synthesised one.
				const FString Partner = FindDottedCollisionPartner(Key, Keys);
				return MakeError(FString::Printf(
					TEXT("'%s' and '%s' both address the same field; supply only one"),
					*Key, Partner.IsEmpty() ? *Segments[0] : *Partner));
			}

			Current->SetField(Segments.Last(), Value);

			// The top-level field this key desugars into is not a name the caller wrote, so a later
			// miss on it has nothing of theirs to quote back. Record the first dotted key that
			// produced it; the caller of this function uses it to name that key instead.
			if (!OutDesugaredTopLevelKeys.Contains(Segments[0]))
			{
				OutDesugaredTopLevelKeys.Add(Segments[0], Key);
			}
		}

		return MakeValue();
	}

	TValueOrError<FResolved, FString> ResolveOnObject(UObject* Object, const FString& Path, bool bForWrite)
	{
		TValueOrError<TArray<FSegment>, FString> Parsed = Parse(Path);
		if (Parsed.HasError())
		{
			return MakeError(Parsed.GetError());
		}
		const TArray<FSegment>& Segments = Parsed.GetValue();

		const UStruct* CurrentStruct = Object->GetClass();
		void* CurrentMemory = Object;

		FResolved Resolved;
		Resolved.Path = Render(Segments);

		for (int32 SegmentIndex = 0; SegmentIndex < Segments.Num(); ++SegmentIndex)
		{
			const FSegment& Segment = Segments[SegmentIndex];
			const bool bMoreSegmentsFollow = SegmentIndex + 1 < Segments.Num();

			FProperty* Property = PropertyListing::FindPropertyByName(CurrentStruct, Segment.Name);
			if (!Property)
			{
				return MakeError(PropertyListing::DescribeUnknownSegment(
					CurrentStruct, Segment.Name, SegmentIndex, Resolved.Path));
			}

			void* PropertyAddress = Property->ContainerPtrToValuePtr<void>(CurrentMemory);

			// Narrowed is the element/value type once a subscript selects into a container; it is
			// what gets leaf-returned or descended into. Property itself (pre-narrowing) is what
			// goes on Chain and what ElementIndices is keyed by, matching FPropertyImportContext.
			FProperty* NarrowedProperty = Property;
			void* NarrowedAddress = PropertyAddress;
			bool bNarrowedToStaticArrayElement = false;
			int32 StaticArrayElementIndex = INDEX_NONE;

			switch (Segment.Subscript)
			{
			case ESubscriptKind::Index:
			case ESubscriptKind::Key:
				{
					TValueOrError<FSubscriptResult, FSubscriptError> Subscripted =
						ApplySubscript(Segment, Property, PropertyAddress);
					if (Subscripted.HasError())
					{
						return MakeError(
							RenderSubscriptErrorForResolve(Subscripted.GetError(), Segment, Property, bForWrite));
					}
					const FSubscriptResult& Result = Subscripted.GetValue();
					NarrowedProperty = const_cast<FProperty*>(Result.Property);
					NarrowedAddress = const_cast<void*>(Result.Address);
					if (Result.LogicalIndex != INDEX_NONE)
					{
						Resolved.ElementIndices.Add(Property->GetName(), Result.LogicalIndex);
					}
					bNarrowedToStaticArrayElement = Result.bStaticArrayElement;
					StaticArrayElementIndex = Result.LogicalIndex;
				}
				break;

			case ESubscriptKind::None:
				if (bMoreSegmentsFollow &&
					(Property->IsA<FArrayProperty>() || Property->IsA<FSetProperty>() ||
						Property->IsA<FMapProperty>() || Property->ArrayDim > 1))
				{
					return MakeError(FString::Printf(
						TEXT("'%s' is a container; supply an index or key to address one element"),
						*Segment.Name));
				}
				break;
			}

			Resolved.Chain.Add(Property);

			if (bMoreSegmentsFollow)
			{
				if (CastField<FObjectPropertyBase>(NarrowedProperty))
				{
					return MakeError(FString::Printf(
						TEXT("'%s' is an object reference; paths do not cross object references"),
						*Segment.Name));
				}
				FStructProperty* StructProp = CastField<FStructProperty>(NarrowedProperty);
				if (!StructProp)
				{
					return MakeError(FString::Printf(
						TEXT("'%s' is a %s, which has no fields to address further"),
						*Segment.Name, *NarrowedProperty->GetCPPType()));
				}
				if (ToolsetJson::HasCustomImporter(StructProp))
				{
					return MakeError(TEXT(
						"this property's fields are defined by a converter and cannot be addressed by path"));
				}
				CurrentStruct = StructProp->Struct;
				CurrentMemory = NarrowedAddress;
			}
			else
			{
				Resolved.LeafProperty = NarrowedProperty;
				Resolved.LeafAddress = NarrowedAddress;
				if (bNarrowedToStaticArrayElement)
				{
					Resolved.LeafStaticArrayIndex = StaticArrayElementIndex;
				}
			}
		}

		return MakeValue(Resolved);
	}
}
