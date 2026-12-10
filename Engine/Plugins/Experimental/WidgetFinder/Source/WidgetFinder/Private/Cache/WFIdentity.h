// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "WFCoreTypes.h"

/**
 * Builds the canonical selector path identifying a Slate widget, plus the compact hash key the store looks
 * up by.
 *
 * A raw SWidget pointer is only valid in the frame it was observed, so widgets are keyed by a structural
 * identity instead: an absolute selector path whose every segment is unique among its siblings, and which
 * is a valid query in its own right. The selector is stored for display and querying, its CityHash64 is the
 * primary key. So a widget keeps its id across flushes for as long as the selector is stable, letting an
 * upsert update the row in place.
 */
namespace UE::WidgetFinder::Private::Identity
{
	/**
	 * One selector segment: the widget's type, optionally a semantic anchor predicate (name, text) and a
	 * positional nthtype disambiguator. The anchor value is escaped so it stays a literal, not a glob.
	 *
	 * @param AnchorKey      Predicate key for the anchor, or empty for none.
	 * @param AnchorValue    Anchor value, or empty for none.
	 * @param NthTypeOrNone  Index among same-type siblings, or INDEX_NONE to omit.
	 */
	FString ComposeSegment(const FString& TypeName, const FString& AnchorKey, const FString& AnchorValue, int32 NthTypeOrNone);

	/** Hash a full selector path to the stable-id key. Never returns the invalid (zero) id. */
	FWidgetId HashSelector(const FString& Selector);
}
