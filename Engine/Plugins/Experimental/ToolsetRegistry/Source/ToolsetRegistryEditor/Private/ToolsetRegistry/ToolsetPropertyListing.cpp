// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetPropertyListing.h"

#include "Containers/Set.h"
#include "Editor.h"
#include "Internationalization/Regex.h"
#include "JsonObjectConverter.h"
#include "Math/NumericLimits.h"
#include "Misc/Optional.h"
#include "PropertyAccessCheck.h"
#include "ToolsetRegistry/ToolsetErrorReporting.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/ToolsetPropertyPath.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/UnrealType.h"

namespace UE::ToolsetRegistry::Internal::PropertyListing
{
	FString ToWireKey(const FProperty* Property)
	{
		return Property ? FJsonObjectConverter::StandardizeCase(Property->GetAuthoredName()) : FString();
	}

	FProperty* FindPropertyByName(const UStruct* Struct, FStringView Name)
	{
		if (!Struct)
		{
			return nullptr;
		}
		// FName (mangled for a Verse property)?
		if (FProperty* Property = PropertyAccessUtil::FindPropertyByName(FName(Name, FNAME_Find), Struct))
		{
			return Property;
		}
		// Authored name?
		for (FProperty* Property : TFieldRange<FProperty>(Struct))
		{
			if (Name.Equals(ToWireKey(Property), ESearchCase::IgnoreCase))
			{
				return Property;
			}
		}
		return nullptr;
	}

	FString SummarizeWireFieldNames(const UStruct* Container, const FString& BadName, const FString& ListHint)
	{
		TArray<FString> Names;
		if (Container)
		{
			for (TFieldIterator<FProperty> It(Container); It; ++It)
			{
				// A suggestion must withhold whatever a listing withholds: an unfiltered walk names
				// deprecated properties, properties the read gate refuses, and properties the
				// permission list hides - none of which any list or get entry point would disclose.
				if (IsPropertyListable(Container, *It, /*bUserVisiblePropertiesOnly=*/true))
				{
					Names.Add(ToWireKey(*It));
				}
			}
		}
		return FStringSimilaritySummarizer(BadName).Summarize(Names, ListHint);
	}

	FString DescribeUnknownSegment(
		const FString& ContainerName, const FString& CandidateSummary, const FString& SegmentName,
		int32 SegmentIndex, const FString& FullPath)
	{
		FString Message = FString::Printf(TEXT("no property named '%s'"), *SegmentName);
		// The position clause only earns its space on a genuinely multi-segment path; on a
		// single-segment one it would repeat the segment the message already names.
		if (SegmentIndex != INDEX_NONE && !FullPath.IsEmpty() && FullPath != SegmentName)
		{
			Message += FString::Printf(TEXT(" (segment %d of '%s')"), SegmentIndex + 1, *FullPath);
		}
		if (!ContainerName.IsEmpty())
		{
			Message += FString::Printf(TEXT(" on '%s'"), *ContainerName);
		}
		return Message + FString::Printf(TEXT("; closest matches: %s"), *CandidateSummary);
	}

	FString DescribeUnknownSegment(
		const UStruct* Container, const FString& SegmentName, int32 SegmentIndex,
		const FString& FullPath, const FString& ListHint)
	{
		return DescribeUnknownSegment(
			Container ? Container->GetName() : FString(),
			SummarizeWireFieldNames(Container, SegmentName, ListHint),
			SegmentName, SegmentIndex, FullPath);
	}

	bool IsPropertyListable(const UStruct* Owner, const FProperty* Property, bool bUserVisiblePropertiesOnly)
	{
		if (!Property)
		{
			return false;
		}
		if (Property->HasAnyPropertyFlags(CPF_Deprecated))
		{
			return false;
		}
		if (!bUserVisiblePropertiesOnly)
		{
			return true;
		}

		if (!Property->HasAnyPropertyFlags(ToolsetJson::GetCheckFlags(bUserVisiblePropertiesOnly)))
		{
			return false;
		}

		return UE::PropertyEditor::CheckCanGetProperty(Owner, Property).IsAllowed();
	}

	namespace
	{
		constexpr int32 MapKeyCap = 8;

		/** True when the walk must stop here rather than descend into fields. */
		bool IsLeaf(const FProperty* Property)
		{
			// Object references never descend: a container of instanced sub-objects can hold a
			// different concrete class per element, which the one-element-type rendering cannot
			// express. Converter-owned properties never descend either, because the converter, not
			// the FProperty layout, defines what fields exist.
			return Property->IsA<FObjectPropertyBase>() ||
				ToolsetJson::HasCustomImporter(Property);
		}

		/** Matches the filter against a property's wire key and its Keywords metadata separately, so no match can span the two. */
		bool PassesNameFilter(const FString& WireKey, const FProperty* Property, const FRegexPattern* NameFilter)
		{
			if (!NameFilter || FRegexMatcher(*NameFilter, WireKey).FindNext())
			{
				return true;
			}
			const FString& Keywords = Property->GetMetaData(TEXT("Keywords"));
			return !Keywords.IsEmpty() && FRegexMatcher(*NameFilter, Keywords).FindNext();
		}

		/** Renders "[0..2]" style occupancy for N elements, or "[]" when empty. */
		FString RenderCountBracket(int32 Num)
		{
			if (Num <= 0)
			{
				return TEXT("[]");
			}
			// A single element renders as a usable index rather than a degenerate range, so the one
			// case a caller can paste verbatim is also correct.
			return Num == 1 ? TEXT("[0]") : FString::Printf(TEXT("[0..%d]"), Num - 1);
		}

		/**
		 * Escapes a map key for the bracket list.
		 *
		 * Backslash and double-quote are escaped because the path grammar decodes exactly those two.
		 * A line break is escaped to keep the listing one line per property; the grammar cannot decode
		 * the result, but such a key is unaddressable either way, and a key that fails to match is a
		 * local error where a split line corrupts the format for every consumer.
		 */
		FString EscapeMapKey(const FString& Key)
		{
			FString Escaped = Key.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""));
			Escaped.ReplaceInline(TEXT("\r"), TEXT("\\r"));
			Escaped.ReplaceInline(TEXT("\n"), TEXT("\\n"));
			return Escaped;
		}

		/** Renders the bracket for a container property, given its live element count or null memory. */
		FString RenderBracket(const FProperty* Property, const void* ValuePtr)
		{
			// A static C-array is a container without a helper, and ArrayDim is a property of the
			// type, so it renders the same with or without memory.
			if (Property->ArrayDim > 1)
			{
				return RenderCountBracket(Property->ArrayDim);
			}

			const bool bIsContainer = Property->IsA<FArrayProperty>() ||
				Property->IsA<FSetProperty>() || Property->IsA<FMapProperty>();
			if (!bIsContainer)
			{
				return FString();
			}
			if (!ValuePtr)
			{
				return TEXT("[?]");
			}

			if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
			{
				FScriptMapHelper Helper(MapProperty, ValuePtr);
				TArray<FString> Keys;
				// Map storage is sparse: Num() is not GetMaxIndex(), so iterate by validity.
				for (int32 Index = 0; Index < Helper.GetMaxIndex() && Keys.Num() < MapKeyCap; ++Index)
				{
					if (!Helper.IsValidIndex(Index))
					{
						continue;
					}
					FString Key;
					MapProperty->KeyProp->ExportTextItem_Direct(
						Key, Helper.GetKeyPtr(Index), nullptr, nullptr, PPF_None);
					Keys.Add(FString::Printf(TEXT("\"%s\""), *EscapeMapKey(Key)));
				}
				if (Keys.IsEmpty())
				{
					return TEXT("[]");
				}
				const int32 Withheld = Helper.Num() - Keys.Num();
				return Withheld > 0
					? FString::Printf(TEXT("[%s, ... +%d more]"), *FString::Join(Keys, TEXT(", ")), Withheld)
					: FString::Printf(TEXT("[%s]"), *FString::Join(Keys, TEXT(", ")));
			}

			if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
			{
				// A bare count, not a range: a range would advertise indices that are not legal.
				const int32 Num = FScriptSetHelper(SetProperty, ValuePtr).Num();
				return Num <= 0 ? TEXT("[]") : FString::Printf(TEXT("[%d]"), Num);
			}

			const FArrayProperty* ArrayProperty = CastFieldChecked<FArrayProperty>(Property);
			return RenderCountBracket(FScriptArrayHelper(ArrayProperty, ValuePtr).Num());
		}

		TArray<FString> RenderProperty(const FProperty* Property, const void* ValuePtr, bool bUserVisiblePropertiesOnly,
			const FRegexPattern* NameFilter, int32 RemainingDepth, TSet<const UStruct*>& StructsOnStack, const FString& ParentPath);

		/**
		 * Renders the descendants of one property as path lines under ParentPath, when depth allows: unset when a
		 * cycle or the depth limit stopped the expansion, empty for a leaf or a struct with nothing listed under it.
		 */
		TOptional<TArray<FString>> RenderChildren(
			const FProperty* Property, const void* ValuePtr, bool bUserVisiblePropertiesOnly,
			const FRegexPattern* NameFilter, int32 RemainingDepth, TSet<const UStruct*>& StructsOnStack, const FString& ParentPath)
		{
			TArray<FString> Children;
			if (IsLeaf(Property))
			{
				return Children;
			}
			// A set's element type never expands: index access into a set is rejected, so there is
			// no path that could ever address one element to show its fields.
			if (Property->IsA<FSetProperty>())
			{
				return Children;
			}

			// A container's own children come from its element type, not from its own fields: an
			// array has no fields of its own, so what expands is the element type. Which element
			// lends its memory is deliberately not a question this answers - one element's occupancy
			// is not a fact about its siblings, and silently reporting the first element's counts
			// would read as describing all of them. Crossing a container therefore drops to a
			// type-only listing from here down, which is what "[?]" reports.
			const FProperty* InnerProperty = Property;
			const void* InnerValuePtr = ValuePtr;
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
			{
				InnerProperty = ArrayProperty->Inner;
				InnerValuePtr = nullptr;
			}
			else if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
			{
				InnerProperty = MapProperty->ValueProp;
				InnerValuePtr = nullptr;
			}
			else if (Property->ArrayDim > 1)
			{
				// A static C-array is its own element type: only the memory narrows, and narrowing it
				// would again mean picking an element.
				InnerValuePtr = nullptr;
			}

			const FStructProperty* StructProperty = CastField<FStructProperty>(InnerProperty);
			if (!StructProperty || IsLeaf(StructProperty))
			{
				return Children;
			}
			if (StructsOnStack.Contains(StructProperty->Struct))
			{
				return NullOpt;
			}
			if (--RemainingDepth <= 0)
			{
				return NullOpt;
			}

			StructsOnStack.Add(StructProperty->Struct);
			for (TFieldIterator<FProperty> It(StructProperty->Struct); It; ++It)
			{
				if (!IsPropertyListable(StructProperty->Struct, *It, bUserVisiblePropertiesOnly))
				{
					continue;
				}
				const void* ChildValuePtr = InnerValuePtr ? It->ContainerPtrToValuePtr<void>(InnerValuePtr) : nullptr;
				Children.Append(RenderProperty(
					*It, ChildValuePtr, bUserVisiblePropertiesOnly, NameFilter, RemainingDepth, StructsOnStack, ParentPath));
			}
			StructsOnStack.Remove(StructProperty->Struct);
			return Children;
		}

		/**
		 * Renders one property as a path line under ParentPath and, when depth allows, its descendants as the lines after it.
		 * Empty when NameFilter rejects the property and no rendered descendant passes it.
		 *
		 * @param NameFilter Null for no filter. A rejected property gets no line of its own and survives only as the
		 *        prefix of the descendant lines that pass.
		 * @param StructsOnStack Struct types being expanded by an enclosing call on this same path. A
		 *        struct that revisits one stops rather than recursing without bound. Sibling
		 *        occurrences elsewhere are unaffected: each call sees only its own ancestors.
		 */
		TArray<FString> RenderProperty(
			const FProperty* Property, const void* ValuePtr, bool bUserVisiblePropertiesOnly,
			const FRegexPattern* NameFilter, int32 RemainingDepth,
			TSet<const UStruct*>& StructsOnStack, const FString& ParentPath)
		{
			const FString WireKey = ToWireKey(Property);
			const FString Path = ParentPath.IsEmpty() ? WireKey : ParentPath + TEXT(".") + WireKey;
			const bool bPassesFilter = PassesNameFilter(WireKey, Property, NameFilter);
			// A pass stops filtering below it, so a matched struct lists its fields as an unfiltered call would,
			// rather than as a bare name that reads as a leaf.
			TOptional<TArray<FString>> Descendants = RenderChildren(Property, ValuePtr, bUserVisiblePropertiesOnly,
				bPassesFilter ? nullptr : NameFilter, RemainingDepth, StructsOnStack, Path);
			const bool bHasDescendants = Descendants.IsSet() && !Descendants->IsEmpty();
			if (!bPassesFilter && !bHasDescendants)
			{
				return {};
			}

			TArray<FString> Lines;
			if (!Descendants.IsSet())
			{
				Lines.Add(Path + RenderBracket(Property, ValuePtr) + TEXT(" {...}"));
				return Lines;
			}
			if (bPassesFilter)
			{
				Lines.Add(Path + RenderBracket(Property, ValuePtr));
			}
			Lines.Append(MoveTemp(*Descendants));
			return Lines;
		}

		/** Where a resolved RootPath segment landed: the property named, and its live memory. */
		struct FResolvedSegment
		{
			const FProperty* Property = nullptr;
			const void* ValuePtr = nullptr;
		};

		/** Describes the legal index range for an out-of-range subscript error, without brackets. */
		FString DescribeLegalRange(int32 Num)
		{
			if (Num <= 0)
			{
				return TEXT("no legal index (the container is empty)");
			}
			return Num == 1 ? TEXT("0") : FString::Printf(TEXT("0..%d"), Num - 1);
		}

		/**
		 * Finds Segment.Name on Struct by FName or wire key.
		 *
		 * Applies the same listability check as a direct listing, so a RootPath cannot enumerate a
		 * subtree under a property that would otherwise be refused. A hidden property is reported
		 * identically to a nonexistent one, so the two cannot be told apart.
		 */
		TValueOrError<FResolvedSegment, FString> ResolveSegmentProperty(
			const PropertyPath::FSegment& Segment, int32 SegmentIndex, const FString& FullPath,
			const UStruct* Struct, const void* Container, bool bUserVisiblePropertiesOnly)
		{
			FProperty* Property = FindPropertyByName(Struct, Segment.Name);
			if (!Property || !IsPropertyListable(Struct, Property, bUserVisiblePropertiesOnly))
			{
				return MakeError(
					DescribeUnknownSegment(Struct, Segment.Name, SegmentIndex, FullPath));
			}
			FResolvedSegment Resolved;
			Resolved.Property = Property;
			Resolved.ValuePtr = Container ? Property->ContainerPtrToValuePtr<void>(Container) : nullptr;
			return MakeValue(Resolved);
		}

		/**
		 * Turns PropertyPath::ApplySubscript's structural failure into the listing's message text.
		 * Phrased for a caller browsing a type/instance tree rather than resolving one property for
		 * read/write.
		 */
		FString RenderSubscriptErrorForListing(
			const PropertyPath::FSubscriptError& Error, const PropertyPath::FSegment& Segment)
		{
			using PropertyPath::ESubscriptFailure;
			switch (Error.Kind)
			{
			case ESubscriptFailure::IndexOutOfRange:
				return FString::Printf(TEXT("index %d out of range for '%s' (valid range %s)"),
					Segment.Index, *Segment.Name, *DescribeLegalRange(Error.Num));
			case ESubscriptFailure::NoInstance:
				// Two recoveries, because a class listing can reach this: supply an object, or drop
				// the subscript and describe the element type without one.
				return FString::Printf(
					TEXT("cannot %s '%s': no instance was listed; list an object, or omit the "
						"subscript to describe the element type"),
					Segment.Subscript == PropertyPath::ESubscriptKind::Index ? TEXT("index") : TEXT("key"),
					*Segment.Name);
			case ESubscriptFailure::NotKeyable:
				return FString::Printf(TEXT("'%s' does not support key access"), *Segment.Name);
			case ESubscriptFailure::MapKeyError:
				return Error.Detail;
			case ESubscriptFailure::NotIndexable:
			case ESubscriptFailure::SetIsNotIndexable:
			default:
				return FString::Printf(TEXT("'%s' does not support index access"), *Segment.Name);
			}
		}
	}

	TValueOrError<TArray<FString>, FString> RenderInstanceNames(
		const UStruct* Struct, const void* Container, bool bUserVisiblePropertiesOnly,
		const FString& RootPath, const FString& NameFilter, int32 MaxDepth)
	{
		TOptional<FRegexPattern> NameFilterPattern;
		if (!NameFilter.IsEmpty())
		{
			NameFilterPattern.Emplace(NameFilter, ERegexPatternFlags::CaseInsensitive);
			if (!NameFilterPattern->IsValid())
			{
				return MakeError(FString::Printf(TEXT("NameFilter '%s' is not a valid regular expression"), *NameFilter));
			}
		}

		const UStruct* CurrentStruct = Struct;
		const void* CurrentContainer = Container;

		if (!RootPath.IsEmpty())
		{
			TValueOrError<TArray<PropertyPath::FSegment>, FString> Parsed = PropertyPath::Parse(RootPath);
			if (Parsed.HasError())
			{
				return MakeError(Parsed.GetError());
			}

			const TArray<PropertyPath::FSegment>& Segments = Parsed.GetValue();
			for (int32 SegmentIndex = 0; SegmentIndex < Segments.Num(); ++SegmentIndex)
			{
				const PropertyPath::FSegment& Segment = Segments[SegmentIndex];
				TValueOrError<FResolvedSegment, FString> Resolved = ResolveSegmentProperty(
					Segment, SegmentIndex, RootPath, CurrentStruct, CurrentContainer, bUserVisiblePropertiesOnly);
				if (Resolved.HasError())
				{
					return MakeError(Resolved.GetError());
				}

				TValueOrError<PropertyPath::FSubscriptResult, PropertyPath::FSubscriptError> Subscripted =
					PropertyPath::ApplySubscript(Segment, Resolved.GetValue().Property, Resolved.GetValue().ValuePtr);
				if (Subscripted.HasError())
				{
					return MakeError(RenderSubscriptErrorForListing(Subscripted.GetError(), Segment));
				}

				const FProperty* ResolvedProperty = Subscripted.GetValue().Property;
				const void* ResolvedAddress = Subscripted.GetValue().Address;

				// An unsubscripted container crosses to its element type carrying no memory, the same
				// way the walk below treats every container it meets: the shape is knowable without
				// naming an element, the occupancy underneath is not. A set is the exception, since no
				// index or key addresses a set element and so no path leads under one.
				if (Segment.Subscript == PropertyPath::ESubscriptKind::None)
				{
					if (ResolvedProperty->IsA<FSetProperty>())
					{
						return MakeError(FString::Printf(
							TEXT("'%s' is a set: its elements cannot be addressed individually, "
								"so there is nothing to list under it"),
							*Segment.Name));
					}
					if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(ResolvedProperty))
					{
						ResolvedProperty = ArrayProperty->Inner;
						ResolvedAddress = nullptr;
					}
					else if (const FMapProperty* MapProperty = CastField<FMapProperty>(ResolvedProperty))
					{
						ResolvedProperty = MapProperty->ValueProp;
						ResolvedAddress = nullptr;
					}
					else if (ResolvedProperty->ArrayDim > 1)
					{
						ResolvedAddress = nullptr;
					}
				}

				const FStructProperty* StructProperty = CastField<FStructProperty>(ResolvedProperty);
				if (!StructProperty || IsLeaf(StructProperty))
				{
					return MakeError(FString::Printf(
						TEXT("'%s' does not contain properties to list"), *Segment.Name));
				}
				CurrentStruct = StructProperty->Struct;
				CurrentContainer = ResolvedAddress;
			}
		}

		const int32 RemainingDepth = MaxDepth <= 0 ? MAX_int32 : MaxDepth;
		TSet<const UStruct*> StructsOnStack{ CurrentStruct };
		TArray<FString> Lines;
		for (TFieldIterator<FProperty> It(CurrentStruct); It; ++It)
		{
			if (!IsPropertyListable(CurrentStruct, *It, bUserVisiblePropertiesOnly))
			{
				continue;
			}
			const void* ValuePtr = CurrentContainer ? It->ContainerPtrToValuePtr<void>(CurrentContainer) : nullptr;
			Lines.Append(RenderProperty(
				*It, ValuePtr, bUserVisiblePropertiesOnly, NameFilterPattern.GetPtrOrNull(), RemainingDepth, StructsOnStack, FString()));
		}
		return MakeValue(MoveTemp(Lines));
	}

	namespace
	{
		/**
		 * Finds the object holding a schema node's nested "properties" dict: the node itself, or one
		 * container hop through "items" (array/set) or "additionalProperties" (map). A hop costs the
		 * same depth as a nested struct field, so pruning treats both uniformly.
		 */
		TSharedPtr<FJsonObject> FindPropertiesOwner(const TSharedRef<FJsonObject>& Node)
		{
			if (Node->HasField(TEXT("properties")))
			{
				return Node;
			}
			const TSharedPtr<FJsonObject>* Wrapped = nullptr;
			if ((Node->TryGetObjectField(TEXT("items"), Wrapped) ||
					Node->TryGetObjectField(TEXT("additionalProperties"), Wrapped)) &&
				Wrapped && Wrapped->IsValid() && (*Wrapped)->HasField(TEXT("properties")))
			{
				return *Wrapped;
			}
			return nullptr;
		}

		/** Strips Node's fields once RemainingDepth is exhausted, otherwise recurses one level down. */
		void PruneBelowDepth(const TSharedRef<FJsonObject>& Node, int32 RemainingDepth)
		{
			TSharedPtr<FJsonObject> Owner = FindPropertiesOwner(Node);
			if (!Owner)
			{
				return;
			}
			if (RemainingDepth <= 0)
			{
				// "required" names the same fields as "properties", so leaving it behind would make a
				// pruned node go on advertising fields it no longer describes.
				Owner->RemoveField(TEXT("properties"));
				Owner->RemoveField(TEXT("required"));
				return;
			}
			// FindPropertiesOwner proves the field is present, not that it is an object: the schema is
			// data-driven, so a non-object "properties" is input to reject rather than an invariant.
			const TSharedPtr<FJsonObject>* NestedProperties = nullptr;
			if (!Owner->TryGetObjectField(TEXT("properties"), NestedProperties))
			{
				return;
			}
			for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : (*NestedProperties)->Values)
			{
				if (const TSharedPtr<FJsonObject> ChildNode = Pair.Value->AsObject())
				{
					PruneBelowDepth(ChildNode.ToSharedRef(), RemainingDepth - 1);
				}
			}
		}
	}

	TValueOrError<TSharedPtr<FJsonObject>, FString> ExtractSchemaSubtree(
		const TSharedRef<FJsonObject>& PropertiesSchema, const UStruct* Struct,
		const FString& RootPath, int32 MaxDepth)
	{
		TSharedPtr<FJsonObject> CurrentProperties = PropertiesSchema;

		if (!RootPath.IsEmpty())
		{
			TValueOrError<TArray<PropertyPath::FSegment>, FString> Parsed = PropertyPath::Parse(RootPath);
			if (Parsed.HasError())
			{
				return MakeError(Parsed.GetError());
			}

			const TArray<PropertyPath::FSegment>& Segments = Parsed.GetValue();
			for (int32 SegmentIndex = 0; SegmentIndex < Segments.Num(); ++SegmentIndex)
			{
				const PropertyPath::FSegment& Segment = Segments[SegmentIndex];
				TSharedPtr<FJsonObject> ResolvedNode;
				for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : CurrentProperties->Values)
				{
					if (Pair.Key.ToView().Equals(Segment.Name, ESearchCase::IgnoreCase))
					{
						ResolvedNode = Pair.Value->AsObject();
						break;
					}
				}
				if (!ResolvedNode)
				{
					TArray<FString> Siblings;
					for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : CurrentProperties->Values)
					{
						Siblings.Add(FString(Pair.Key.ToView()));
					}
					// Struct names the type the schema was generated from, which is only what a
					// deeper segment was matched against for the first segment; past that the walk is
					// over JSON nodes whose own type it cannot name, so it names nothing instead.
					return MakeError(DescribeUnknownSegment(
						SegmentIndex == 0 && Struct ? Struct->GetName() : FString(),
						FStringSimilaritySummarizer(Segment.Name).Summarize(Siblings, FString()),
						Segment.Name, SegmentIndex, RootPath));
				}

				// A subscript addresses one element, which requires an instance to address it in. This
				// walk is over a generated schema and never has one, so a subscript is refused rather
				// than disregarded: disregarding it silently returned the same answer as omitting it,
				// leaving the caller believing the bracket had selected something. The instance walk
				// refuses the identical path when handed a class, for the same reason.
				if (Segment.Subscript != PropertyPath::ESubscriptKind::None)
				{
					return MakeError(FString::Printf(
						TEXT("cannot subscript '%s': a schema describes types, so there is no element "
							"to address; omit the subscript to describe the element type"),
						*Segment.Name));
				}

				const TSharedPtr<FJsonObject>* Wrapped = nullptr;
				const bool bHasItems = ResolvedNode->TryGetObjectField(TEXT("items"), Wrapped);
				const bool bIsMapLike = !bHasItems &&
					ResolvedNode->TryGetObjectField(TEXT("additionalProperties"), Wrapped);

				// A set reaches the schema as an array carrying "uniqueItems", which the generator sets
				// for nothing else, so that flag is the only thing separating the two shapes here. No
				// element of a set is addressable even with an instance, so unlike an array there is
				// nothing under one to describe.
				bool bUniqueItems = false;
				ResolvedNode->TryGetBoolField(TEXT("uniqueItems"), bUniqueItems);
				const bool bIsSet = bHasItems && bUniqueItems;
				const bool bIsArrayLike = bHasItems && !bIsSet;
				if (bIsSet)
				{
					return MakeError(FString::Printf(
						TEXT("'%s' is a set: its elements cannot be addressed individually, "
							"so there is nothing to list under it"),
						*Segment.Name));
				}
				// A set is deliberately excluded: eliding it would answer with the element type's
				// subtree for a root whose elements can never be reached.
				if ((bIsArrayLike || bIsMapLike) && Wrapped && Wrapped->IsValid())
				{
					ResolvedNode = *Wrapped;
				}

				const TSharedPtr<FJsonObject>* NestedProperties = nullptr;
				if (!ResolvedNode || !ResolvedNode->TryGetObjectField(TEXT("properties"), NestedProperties))
				{
					return MakeError(FString::Printf(
						TEXT("'%s' does not contain properties to list"), *Segment.Name));
				}
				CurrentProperties = *NestedProperties;
			}
		}

		if (MaxDepth > 0)
		{
			for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : CurrentProperties->Values)
			{
				if (const TSharedPtr<FJsonObject> ChildNode = Pair.Value->AsObject())
				{
					PruneBelowDepth(ChildNode.ToSharedRef(), MaxDepth - 1);
				}
			}
		}

		return MakeValue(CurrentProperties);
	}
}
