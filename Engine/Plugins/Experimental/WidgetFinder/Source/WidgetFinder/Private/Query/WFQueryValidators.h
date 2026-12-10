// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Query/WFQueryValue.h"
#include "Templates/ValueOrError.h"

/**
 * Parses one raw literal argument into a typed value, once at parse time, or returns the error the panel and
 * agent surface. Only the token's shape is decided here: what values that token is then allowed to hold is a
 * parameter's rule, which the parser runs afterwards on the result.
 */
namespace UE::WidgetFinder::Private::Validator
{
	/**
	 * Dispatches on the context's Type: a match-any token short-circuits when bAllowMatchAny, otherwise it
	 * parses a Bool, a signed Int, or an anchored glob String, rejecting a `*` inside the value unless bAllowPartialMatch.
	 */
	TValueOrError<FQueryValue, FText> Default(const FQueryArgContext& Context);
}
