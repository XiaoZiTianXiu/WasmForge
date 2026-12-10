// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

class FJsonObject;
class FProperty;
class UObject;

/// The dotted-path grammar, live-object resolution, and subscript-narrowing shared by the Object
/// toolset's list, get and set entry points.
namespace UE::ToolsetRegistry::Internal::PropertyPath
{
	/** What a segment's bracket addresses. */
	enum class ESubscriptKind : uint8
	{
		/// No bracket: a plain property name.
		None,
		/// [3] - an array, set or static-array element position.
		Index,
		/// ["Alpha"] or [Alpha] - a map key.
		Key,
	};

	/** One `Name`, `Name[3]` or `Name["Alpha"]` step of a path. */
	struct FSegment
	{
		FString Name;
		ESubscriptKind Subscript = ESubscriptKind::None;
		/** Set when Subscript is Index. */
		int32 Index = INDEX_NONE;
		/** Set when Subscript is Key. Holds the unescaped key. */
		FString Key;
	};

	/**
	 * Parses a get/set path such as "BodyInstance.DOFConstraint" or "Mappings[\"Alpha\"].Weight".
	 *
	 * Listing-only bracket forms are rejected by name, because they are what a caller who pasted a
	 * listing line verbatim will have supplied and each one has a different recovery.
	 */
	TValueOrError<TArray<FSegment>, FString> Parse(const FString& Path);

	/** Renders segments back to canonical path text. Round-trips Parse. */
	FString Render(TArrayView<const FSegment> Segments);

	/** True when Path carries any bracket. Selects the write strategy without a full parse. */
	bool HasSubscript(const FString& Path);

	/**
	 * Rewrites dotted keys in PropertiesJson into nested objects in place, so the existing import
	 * path handles them unchanged. Keys carrying a subscript are left in place and named in
	 * OutSubscriptedKeys for the caller to resolve individually.
	 *
	 * @param OutDesugaredTopLevelKeys Maps each top-level field this pass synthesised to one dotted
	 *        key the caller actually wrote that produced it, so a later miss on that field can be
	 *        reported against a key they will recognize.
	 * @return An error when a dotted key and an explicit nested object address the same field, or a
	 *         subscripted key and its bare top-level key both appear, since applying both would make
	 *         write order observable.
	 */
	TValueOrError<void, FString> DesugarDottedKeys(
		const TSharedRef<FJsonObject>& PropertiesJson, TArray<FString>& OutSubscriptedKeys,
		TMap<FString, FString>& OutDesugaredTopLevelKeys);

	/**
	 * True when Key needs no quoting as a map key: a leading letter or underscore, then letters,
	 * digits or underscores. FChar decides what counts as a letter or digit, so this is not
	 * restricted to ASCII.
	 */
	bool IsBareKey(const FString& Key);

	/** A resolved path's leaf, plus everything a write needs to re-enter the notification chain. */
	struct FResolved
	{
		FProperty* LeafProperty = nullptr;
		void* LeafAddress = nullptr;
		/** Member properties outermost-first. Chain[0] is always a direct UObject member. */
		TArray<FProperty*> Chain;
		/**
		 * Logical element index per container property name, for FPropertyImportContext::ElementIndices.
		 * For a map this is the logical (display/iteration-order) index, not FScriptMapHelper's sparse
		 * internal storage slot; the two only coincide until the map has had a removal.
		 */
		TMap<FString, int32> ElementIndices;
		/**
		 * Set when LeafProperty/LeafAddress address one element of a fixed-size C-array, to the index
		 * of that element; INDEX_NONE otherwise. LeafAddress alone cannot distinguish "the whole array"
		 * from "its first element", so this is needed to recover the array's base address.
		 */
		int32 LeafStaticArrayIndex = INDEX_NONE;
		/** Canonical path text, for error messages. */
		FString Path;
	};

	/** Why ApplySubscript could not narrow Property/Address by Segment's subscript. */
	enum class ESubscriptFailure : uint8
	{
		/// Segment.Index is outside the container's (or fixed-size C-array's) legal range.
		IndexOutOfRange,
		/// Segment.Key does not match any entry of the map.
		MapKeyError,
		/// The property is a set, which supports neither read nor write by index.
		SetIsNotIndexable,
		/// The property is not an array, static array, or set, so an index does not apply to it.
		NotIndexable,
		/// The property is not a map, so a key does not apply to it.
		NotKeyable,
		/// Address is null (a type-only listing), so no element can be addressed.
		NoInstance,
	};

	/** ApplySubscript's failure detail, before either caller renders it into message text. */
	struct FSubscriptError
	{
		ESubscriptFailure Kind = ESubscriptFailure::NotIndexable;
		/** Set for IndexOutOfRange: the container's element count (0 for an empty container). */
		int32 Num = 0;
		/** Set for IndexOutOfRange: true when the out-of-range index was into a fixed-size C-array. */
		bool bStaticArray = false;
		/** Set for MapKeyError: a complete, ready-to-render message naming the key and its container. */
		FString Detail;
	};

	/** ApplySubscript's success: the narrowed element, and where it lives. */
	struct FSubscriptResult
	{
		const FProperty* Property = nullptr;
		const void* Address = nullptr;
		/** Logical index/position of the narrowed element, or INDEX_NONE when Subscript was None. */
		int32 LogicalIndex = INDEX_NONE;
		/** True when Property/Address address one element of a fixed-size C-array. */
		bool bStaticArrayElement = false;
	};

	/**
	 * Narrows Property/Address by Segment's subscript (index or key). Shared by ResolveOnObject and
	 * the instance listing so both agree on what an index or key addresses; carries no read/write
	 * access gating of its own; a subscript of ESubscriptKind::None passes Property/Address through
	 * unchanged.
	 */
	TValueOrError<FSubscriptResult, FSubscriptError> ApplySubscript(
		const FSegment& Segment, const FProperty* Property, const void* Address);

	/**
	 * Resolves Path against Object's live memory.
	 *
	 * The error names the segment that failed and how to recover from that particular failure.
	 *
	 * @param bForWrite When true, an out-of-range index additionally names setting the whole
	 *        container as the way to grow it. Reads have no such alternative to offer.
	 */
	TValueOrError<FResolved, FString> ResolveOnObject(
		UObject* Object, const FString& Path, bool bForWrite = false);
}
