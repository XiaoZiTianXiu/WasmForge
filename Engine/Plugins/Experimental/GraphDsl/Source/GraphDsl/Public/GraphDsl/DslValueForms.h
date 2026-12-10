// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"

// Shared compound literal shapes: numeric tuples, structs, and object-reference prefixes.
namespace UE::GraphDsl::Values
{
	// Prefix matching is case-sensitive.
	inline constexpr const TCHAR* ObjPrefix = TEXT("obj:");
	inline constexpr const TCHAR* ClassPrefix = TEXT("class:");
	inline constexpr const TCHAR* SoftPrefix = TEXT("soft:");
	// Heads an instanced struct value: (struct:/Script/Module.Type :Field value ...).
	inline constexpr const TCHAR* StructPrefix = TEXT("struct:");

	// A bare symbol when Text is a safe bare atom, otherwise a string literal.
	GRAPHDSL_API FDslForm BareOrString(const FString& Text);

	// A name the document introduces, such as a bind or a reference: bare when safe, backticked otherwise.
	GRAPHDSL_API FDslForm LocalName(const FString& Name);

	// A name that belongs to the graph, such as a node type or pin label: always backticked.
	inline FDslForm GraphName(const FString& Name) { return FDslForm::MakeExternalName(Name); }

	// A keyword naming a pin, property, or field, backticked.
	inline FDslForm KeywordName(const FString& Key) { return FDslForm::MakeExternalName(TEXT(":") + Key); }

	// Strips a recognized object-reference prefix, leaving OutPath unchanged when none is present.
	GRAPHDSL_API bool StripRefPrefix(const FString& Text, FString& OutPath);

	// True for a plain list of at least two numeric literals.
	GRAPHDSL_API bool IsTupleForm(const FDslForm& Form);

	// True for a list headed by the exact symbol 'struct'.
	GRAPHDSL_API bool IsStructForm(const FDslForm& Form);

	// Parses struct field pairs, ignoring an optional informational type tag and resetting OutPairs.
	GRAPHDSL_API bool ParseStructPairs(const FDslForm& Form, TArray<TPair<FString, const FDslForm*>>& OutPairs);

	// Parses the :Key value pairs of a list from item First on, resetting OutPairs.
	GRAPHDSL_API bool ParseKeywordPairs(const FDslForm& Form, int32 First, TArray<TPair<FString, const FDslForm*>>& OutPairs);
}
