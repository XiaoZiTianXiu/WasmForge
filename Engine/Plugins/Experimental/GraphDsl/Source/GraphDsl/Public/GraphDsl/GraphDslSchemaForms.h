// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/GraphDslDomain.h"

class FProperty;

// Helpers for the shared (node `Name` (in ...) (out ...) (params ...) (determines ...)) format.
namespace UE::GraphDsl::Schema
{
	// Builds a declaration with an external name and a bare symbolic type.
	GRAPHDSL_API FDslForm MakeDecl(const FString& Name, const FString& Type);

	// Builds a declaration with a form-valued type, such as (`Operation` (Enum Add Subtract)).
	GRAPHDSL_API FDslForm MakeDecl(const FString& Name, FDslForm TypeForm);

	// Builds a named schema section from its declarations. Head is a fixed section word.
	GRAPHDSL_API FDslForm MakeSection(const FString& Head, TArray<FDslForm> Decls);

	// Assembles and renders a node schema, omitting empty sections. The node type is a name.
	GRAPHDSL_API FGraphDslNodeSchema MakeNodeSchema(const FString& NodeType,
		TArray<FDslForm> InDecls, TArray<FDslForm> OutDecls, TArray<FDslForm> ParamDecls,
		TArray<FString> DeterminingKeys);

	/** Gives a domain first chance to supply a type form for a property. PropertyTypeForm invokes
	 *  the hook recursively, including for fields and container elements. */
	using FPropertyTypeHook = TFunction<bool(const FProperty& Property, FDslForm& OutForm)>;

	/**
	 * Converts a reflected property to the type form used in node schemas. Enums list their writable
	 * values; common math structs use short names; other structs list one level of editable fields.
	 * Object and class references include their type path, and containers include their element,
	 * key, or value types. Unrecognized properties use their C++ type name.
	 */
	GRAPHDSL_API FDslForm PropertyTypeForm(const FProperty& Property, const FPropertyTypeHook& DialectHook = nullptr);
}
