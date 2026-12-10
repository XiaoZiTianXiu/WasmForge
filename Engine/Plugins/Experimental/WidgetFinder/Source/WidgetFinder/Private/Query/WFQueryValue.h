// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/TVariant.h"
#include "WFQueryTermTypes.h"

namespace UE::WidgetFinder::Private
{
	/** Which state a Bool-kind value requires. Any comes from a `*` argument. */
	enum class EQueryBoolWant : uint8
	{
		Any,
		True,
		False,
	};

	/**
	 * A String argument compiled to an anchored glob: the literal split into the runs between `*` wildcards,
	 * plus the anchoring and case rules. bMatchAny comes from an all-`*` argument, matching any widget that
	 * has the field at all. An empty argument compiles to one empty segment instead, so it matches only an
	 * empty value.
	 */
	struct FQueryStringValue
	{
		TArray<FString> GlobSegments;
		bool bAnchorStart = true;
		bool bAnchorEnd = true;
		bool bCaseSensitive = false;
		bool bMatchAny = false;

		/**
		 * The whole literal when the argument carried no wildcard, else null. A fixed-domain rule compares
		 * against this, not the raw argument, so it reads the same unescaped text the matcher will.
		 */
		const FString* GetExactToken() const
		{
			const bool bExact = !bMatchAny && GlobSegments.Num() == 1 && bAnchorStart && bAnchorEnd;
			return bExact ? &GlobSegments[0] : nullptr;
		}
	};

	/** A Bool argument: the tri-state the query wants. */
	struct FQueryBoolValue
	{
		EQueryBoolWant Want = EQueryBoolWant::Any;
	};

	/** An Int argument: a concrete value, or bMatchAny for a `*` argument. */
	struct FQueryIntValue
	{
		int32 Value = 0;
		bool bMatchAny = false;
	};

	/**
	 * What a validator is handed: the raw, still-escaped literal plus the token shape the parameter and the
	 * bracket form impose. bCaseSensitive comes from a `[...]` argument. The parameter's value constraint is
	 * absent by design, its rule running on the parsed value afterwards rather than on the text, which is
	 * what rejects an empty argument on a fixed-domain parameter such as `checked`.
	 */
	struct FQueryArgContext
	{
		FString RawArg;
		bool bCaseSensitive = false;
		bool bAllowMatchAny = true;
		bool bAllowPartialMatch = true;
		EWidgetFinderQueryParamType Type = EWidgetFinderQueryParamType::String;
	};

	/** Every form a parsed literal takes. The active alternative is the argument's kind. */
	using FQueryValueVariant = TVariant<FQueryStringValue, FQueryBoolValue, FQueryIntValue>;

	/**
	 * A typed literal argument, compiled once at parse time by a validator and stored on the query node, so
	 * per-candidate matching compares without re-parsing.
	 */
	struct FQueryValue
	{
		FQueryValueVariant Value;

		/** A `*` argument, matching every stored value, so no rule has anything to constrain. */
		bool IsMatchAny() const
		{
			if (const FQueryStringValue* String = Value.TryGet<FQueryStringValue>())
			{
				return String->bMatchAny;
			}
			if (const FQueryIntValue* Int = Value.TryGet<FQueryIntValue>())
			{
				return Int->bMatchAny;
			}
			const FQueryBoolValue* Bool = Value.TryGet<FQueryBoolValue>();
			return Bool != nullptr && Bool->Want == EQueryBoolWant::Any;
		}
	};
}
