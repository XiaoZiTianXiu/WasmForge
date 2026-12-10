// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::GraphDsl
{
	// Broad failure category used to frame the formatted error report.
	enum class EGraphDslErrorKind : uint8
	{
		Parse,
		UnknownHead,
		Schema,
		UnresolvedTypes,
		StaleRevision,
		ApplyFailed,
		NoDomain,
		BadArgs,
		Internal,
	};

	// One item in an error report; a failure may collect several.
	struct FGraphDslErrorItem
	{
		// From GraphDslErrorCodes.h; rendered as the item line's leading [code] token.
		FName ErrorCode;

		FString Message;

		// Optional form, document, or asset context for the item.
		FString Context;

		// 1-based source line; zero when unavailable.
		int32 Line = 0;
	};

	/**
	 * A structured DSL error. Kind selects the overall framing; Items carry the per-form detail;
	 * SchemaText, when set, carries the offending node's schema for a Schema error. FormatForModel
	 * renders the complete model-facing string.
	 */
	struct FGraphDslError
	{
		EGraphDslErrorKind Kind = EGraphDslErrorKind::Internal;
		TArray<FGraphDslErrorItem> Items;

		// For schema errors, the node schema needed to correct the call.
		FString SchemaText;

		// Renders the complete model-facing error report.
		GRAPHDSL_API FString FormatForModel() const;

		// Creates an error containing one item.
		GRAPHDSL_API static FGraphDslError Make(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& Context = FString(), int32 Line = 0);
	};
}
