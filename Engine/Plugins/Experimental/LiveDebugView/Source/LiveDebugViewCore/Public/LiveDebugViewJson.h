// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

namespace UE::LiveDebugView
{

/** The failure response: {"ok": false, "errors": [Message]}. */
[[nodiscard]] LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> MakeErrorResponse(const FString& Message);

enum class EJsonStyle : uint8
{
	/** For responses and anything sent over the network. */
	Condensed,
	/** For people reading the log. */
	Pretty
};

[[nodiscard]] LIVEDEBUGVIEWCORE_API FString JsonToString(const FJsonObject& Object, EJsonStyle Style = EJsonStyle::Condensed);

/** Deepest nesting of objects and arrays ParseJson accepts; the parsed tree is destroyed recursively. */
constexpr int32 MaxJsonDepth = 64;

/** Whether Json's brackets are unbalanced, mismatched or nested deeper than MaxJsonDepth, ignoring brackets inside strings. */
[[nodiscard]] LIVEDEBUGVIEWCORE_API bool HasUnsafeJsonNesting(const FString& Json);

/** Null when Json isn't a JSON object or HasUnsafeJsonNesting. */
[[nodiscard]] LIVEDEBUGVIEWCORE_API TSharedPtr<FJsonObject> ParseJson(const FString& Json);

} // namespace UE::LiveDebugView
