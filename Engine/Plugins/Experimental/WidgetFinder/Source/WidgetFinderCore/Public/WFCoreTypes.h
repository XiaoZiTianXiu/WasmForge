// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Templates/TypeHash.h"

namespace UE::WidgetFinder
{
	/**
	 * A widget's structural identity: the CityHash64 of its selector path (see WFIdentity). Stored and looked
	 * up as the integer it already is, the hex form being for logs and the agent API only.
	 *
	 * Zero means "no widget", which is what a window root's parent is, so HashSelector never produces it.
	 * Wrapped rather than a bare uint64 so it cannot be passed where a count or a TEDS row handle belongs.
	 */
	struct FWidgetId
	{
		uint64 Value = 0;

		FWidgetId() = default;
		explicit FWidgetId(uint64 InValue)
			: Value(InValue)
		{
		}

		bool IsValid() const { return Value != 0; }

		/** Sixteen lowercase hex digits, the form logs and the agent API show. FParse::HexNumber64 reads it back. */
		FString ToString() const { return FString::Printf(TEXT("%016llx"), Value); }

		friend bool operator==(FWidgetId A, FWidgetId B) { return A.Value == B.Value; }
		friend bool operator!=(FWidgetId A, FWidgetId B) { return A.Value != B.Value; }

		/** Narrowing to 32 bits only picks the bucket; a hit still compares the whole value. */
		friend uint32 GetTypeHash(FWidgetId Id) { return ::GetTypeHash(Id.Value); }
	};
}
