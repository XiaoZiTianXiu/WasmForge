// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Misc/CoreMiscDefines.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "UObject/NameTypes.h"
#include "WFQueryTermTypes.h"

class SWidget;

/**
 * How another module extends the Widget Finder with its own queryable widget data.
 *
 * A trait has two halves meeting only at a shared meta key: an extractor writes key/value pairs into a
 * record during ingest, and a query term of the same name reads them back. They register separately because
 * the relation is N:M, one extractor emitting several keys and one key fed by several widget types. Use a
 * Meta constant (WFCoreRecord.h) on both sides so the two cannot drift apart.
 *
 * Register from StartupModule, before any query runs: the parser caches raw term pointers on parsed nodes,
 * and ingest reads the extractor tables per widget.
 */
namespace UE::WidgetFinder
{
	/**
	 * Built-in constraints a term parameter can name, beyond what its type guarantees. Named rather than
	 * described, so one instance serves every parameter using it and its wording is written once.
	 */
	namespace QueryRule
	{
		/** Int >= 1: a count, or a step that must move at least one position. */
		inline constexpr const TCHAR* GreaterThanZero = TEXT("GreaterThanZero");

		/** Int >= 0: an index or a size. */
		inline constexpr const TCHAR* GreaterThanOrEqualToZero = TEXT("GreaterThanOrEqualToZero");

		/** The checked/unchecked/undetermined token set. */
		inline constexpr const TCHAR* CheckBoxState = TEXT("CheckBoxState");
	}

	/** Output sink for trait key/value pairs, mirroring FRecord::Meta. */
	using FTraitOutput = TArray<TPair<FName, FString>>;

	/** Pulls data off a widget into the meta output. Runs during ingest, so keep it to O(1) accessors. */
	using FTraitFn = TFunction<void(const SWidget&, FTraitOutput&)>;

	/** Declares the query term that reads one meta key. */
	struct FMetaQueryTermDesc
	{
		/** Meta key, which doubles as the term name. Use a Meta constant. */
		FName Key;

		/** Shown by the GetQuerySyntax grammar-discovery tool. */
		FText Description;

		/** How the stored value is parsed and validated: String, Int or Bool. */
		EWidgetFinderQueryParamType ValueType = EWidgetFinderQueryParamType::String;

		/** The stored value is a Meta::MultiValueSeparator-joined list, matched per element, as isa is. String only. */
		bool bMultiValue = false;

		/** Constrains the value, naming a QueryRule constant. None, the common case, leaves it unrestricted. */
		FName Rule;
	};

	/**
	 * Makes the key usable in queries and self-describing in GetQuerySyntax. Call once per key: a duplicate
	 * is logged and ignored, since two terms of one name would list twice in the grammar. Check
	 * IsMetaQueryTermRegistered first when another module may already own the key and you only mean to add
	 * an extractor for it.
	 */
	UE_INTERNAL WIDGETFINDER_API void RegisterMetaQueryTerm(FMetaQueryTermDesc Desc);

	/** Is a meta term already registered under this key? */
	UE_INTERNAL WIDGETFINDER_API bool IsMetaQueryTermRegistered(FName Key);

	/**
	 * Identifies one registered extractor. Keep it and unregister in ShutdownModule: the registry owns the
	 * callable but the code behind it lives in the registering module's image, so an extractor outliving its
	 * module would be called through a dangling pointer.
	 */
	struct FTraitExtractorHandle
	{
		int32 Id = INDEX_NONE;

		bool IsValid() const { return Id != INDEX_NONE; }
	};

	/**
	 * Register an extractor to run for WidgetType and, with bIncludeSubclasses, every subclass of it, so
	 * "SWidget" that way covers every widget. Additive: extractors never displace one another, so several
	 * modules can contribute to the same type or the same key.
	 */
	UE_INTERNAL WIDGETFINDER_API FTraitExtractorHandle RegisterWidgetTraitExtractor(
		FName WidgetType, FTraitFn Extractor, bool bIncludeSubclasses = false);

	/** Remove an extractor. No-op for an unset or already-removed handle. */
	UE_INTERNAL WIDGETFINDER_API void UnregisterWidgetTraitExtractor(FTraitExtractorHandle Handle);
}
