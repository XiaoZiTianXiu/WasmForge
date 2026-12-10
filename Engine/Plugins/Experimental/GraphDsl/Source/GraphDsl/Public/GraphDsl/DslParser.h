// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "Templates/ValueOrError.h"

namespace UE::GraphDsl
{
	// Parser failure with a 1-based source location and the offending token when available.
	struct FDslParseError
	{
		int32 Line = 0;
		int32 Column = 0;
		FString Token;
		FString Message;
	};

	// Own-line comment group with no following form. Callers warn before dropping it.
	struct FDslDanglingComment
	{
		int32 Line = 0;
		TArray<FString> Lines;
	};

	// DSL tokenizer and parser. Own-line comments attach forward; trailing comments attach backward.
	class FDslParser
	{
	public:
		// Parses top-level forms. OutDanglingComments is meaningful only on success.
		GRAPHDSL_API static TValueOrError<TArray<FDslForm>, FDslParseError> Parse(FStringView Source,
			TArray<FDslDanglingComment>* OutDanglingComments = nullptr);
	};
}
