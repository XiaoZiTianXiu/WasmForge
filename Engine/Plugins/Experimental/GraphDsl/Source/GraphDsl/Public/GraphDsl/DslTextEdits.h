// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/ValueOrError.h"

namespace UE::GraphDsl
{
	// One exact text replacement.
	struct FDslTextEdit
	{
		FString OldString;
		FString NewString;

		// When false, OldString must occur exactly once.
		bool bReplaceAll = false;
	};

	// Identifies the edit that made an atomic replacement batch fail.
	struct FDslTextEditError
	{
		// Failing edit index, or INDEX_NONE for a batch-level error.
		int32 EditIndex = INDEX_NONE;
		FName ErrorCode;
		FString Message;
	};

	// Applies exact replacements in order. The batch is all-or-nothing and skips identity edits.
	GRAPHDSL_API TValueOrError<FString, FDslTextEditError> ApplyTextEdits(
		const FString& BaseText, const TArray<FDslTextEdit>& Edits);
}
