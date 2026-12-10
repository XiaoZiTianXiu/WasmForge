// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimBlueprintDslShared.h"
#include "GraphDsl/DslForm.h"

class FProperty;
class UObject;
class UStruct;

/** Reads and writes the editable properties of graph nodes and anim node structs as `:`Name` value pairs. */
namespace UE::GraphDsl::AnimBlueprintDsl::Props
{
	// A struct or object instance, the defaults it is compared against, and the object that owns it.
	struct FPropertyTarget
	{
		const UStruct* Struct = nullptr;
		void* Instance = nullptr;
		// Same layout as Instance; null when nothing can be compared against.
		const void* Defaults = nullptr;
		UObject* Owner = nullptr;
	};

	// One `:Key value` pair from a node form, keyed by its unquoted name.
	struct FKeywordPair
	{
		FString Key;
		const FDslForm* Value = nullptr;
		int32 Line = 0;
	};

	/** Collects the `:Key value` pairs of Form from Items[First] on, skipping `:!` metadata. A keyword
	 *  without a value is reported and fails the parse. A list item that is not a keyword is collected
	 *  into OutChildren when given, and reported otherwise. */
	bool ParseKeywordPairs(const FDslForm& Form, int32 First, TArray<FKeywordPair>& OutPairs,
		FDiagnostics& Diagnostics, const FString& Context, TArray<const FDslForm*>* OutChildren = nullptr);

	// True when the property is part of the node's editable surface the dialect reads and writes.
	bool IsDialectProperty(const FProperty* Property);

	// Editable properties of Struct in declaration order, minus those named in Skip.
	TArray<const FProperty*> DialectProperties(const UStruct* Struct, const TSet<FName>& Skip);

	/** Appends a `:`Name` value` pair for every editable property that differs from its default.
	 *  Values the codec cannot spell are reported through Diagnostics. */
	void Read(const FPropertyTarget& Target, const TSet<FName>& Skip, TArray<FDslForm>& OutItems,
		FDiagnostics& Diagnostics, const FString& Context);

	/** Writes the pairs naming editable properties of Target. When Target.Defaults is set, every other editable
	 *  property is reset to its default, so the text is authoritative. Keys naming no editable property go to OutUnmatched. */
	void Write(const FPropertyTarget& Target, const TSet<FName>& Skip, const TArray<FKeywordPair>& Pairs,
		TArray<FKeywordPair>& OutUnmatched, FDiagnostics& Diagnostics, const FString& Context);
}
