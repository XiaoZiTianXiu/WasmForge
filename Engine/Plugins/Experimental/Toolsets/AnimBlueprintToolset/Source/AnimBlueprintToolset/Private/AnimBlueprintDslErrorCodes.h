// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslErrorCodes.h"

/** Error codes only the Animation Blueprint dialect raises. */
namespace UE::GraphDsl::AnimBlueprintDsl::ErrorCodes
{
	using namespace UE::GraphDsl::ErrorCodes;

	// --- Graph structure ---
	inline constexpr FLazyName UnsupportedNode(TEXT("unsupported-node"));
	inline constexpr FLazyName UnsupportedConnection(TEXT("unsupported-connection"));
	inline constexpr FLazyName NameTooLong(TEXT("name-too-long"));
	inline constexpr FLazyName UnknownState(TEXT("unknown-state"));
	inline constexpr FLazyName DuplicateState(TEXT("duplicate-state"));
	inline constexpr FLazyName DuplicateKeyword(TEXT("duplicate-keyword"));
	inline constexpr FLazyName MissingRule(TEXT("missing-rule"));
	inline constexpr FLazyName UnknownStateMachine(TEXT("unknown-state-machine"));
	inline constexpr FLazyName MalformedForm(TEXT("malformed-form"));
	inline constexpr FLazyName StaleRule(TEXT("stale-rule"));
	inline constexpr FLazyName InheritsReadOnly(TEXT("inherits-read-only"));

	// --- Rule expressions ---
	inline constexpr FLazyName UnsupportedRule(TEXT("unsupported-rule"));

	// --- Compile verification ---
	inline constexpr FLazyName CompileErrors(TEXT("compile-errors"));
}
