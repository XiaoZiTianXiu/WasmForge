// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "LiveDebugValue.h"
#include "Math/Color.h"
#include "Templates/SharedPointer.h"

class UClass;
class UFunction;
class UObject;
class UWorld;

namespace UE::LiveDebugView
{

struct FExpressionNode;

/** A let's value in one evaluation context, with the error evaluating it raised so every use reports it. */
struct FNamedValue
{
	FValue Value;
	FString Error;
};

using FNamedValueCache = TMap<const FExpressionNode*, FNamedValue>;

struct FEvalContext
{
	UWorld* World = nullptr;

	/** The row being evaluated. Bare identifiers such as Health or Controller.Pawn are resolved against it. */
	UObject* Self = nullptr;

	/** The player the view is evaluated for: their pawn, or their view target when they have no pawn. */
	UObject* Viewer = nullptr;

	double Time = 0.0;

	/** Named values that bare identifiers resolve to before falling back to properties on Self, e.g. tracker stats like "shots". */
	const TMap<FString, FValue>* Variables = nullptr;

	/**
	 * Let values already evaluated in this context, keyed by shared root, so lets referring to each other aren't
	 * re-evaluated exponentially. FExpression::Evaluate provides one per call when null.
	 */
	FNamedValueCache* NamedValues = nullptr;

	/** The row's already-evaluated column values, which column references (FCompileScope::Columns) read. */
	const TArray<FValue>* ColumnValues = nullptr;
};

class FExpression;

/** Named expressions that identifiers and template placeholders can refer to, e.g. a dataset's "let" entries. */
using FExpressionScope = TMap<FString, FExpression>;

/** What an expression may refer to by name when it's compiled. */
struct FCompileScope
{
	/** Lets that identifiers may refer to; may be null. */
	const FExpressionScope* Lets = nullptr;

	/** Lets declared after this expression; referring to one is an error instead of a property path. */
	TConstArrayView<FString> LaterNames;

	/** Dataset columns by index; names matching one read FEvalContext::ColumnValues instead of re-evaluating the column. */
	TConstArrayView<FString> Columns;
};

/**
 * A compiled expression, e.g. `$distance($Self, $Viewer) < 50 ? "Red" : "Green"`; unknown names are compile errors.
 * Paths read UPROPERTYs and IsCallableFunction() functions; a null object part-way along a path makes the path null.
 */
class FExpression
{
public:
	LIVEDEBUGVIEWCORE_API bool Compile(const FString& InSource, const FCompileScope& Scope, FString& OutError);

	/** @param Lets lets that identifiers may refer to; may be null. */
	bool Compile(const FString& InSource, const FExpressionScope* Lets, FString& OutError)
	{
		return Compile(InSource, FCompileScope{ Lets }, OutError);
	}

	/** OutError only receives problems the author can fix, such as an unknown property or a disallowed function. */
	LIVEDEBUGVIEWCORE_API FValue Evaluate(const FEvalContext& Context, FString& OutError) const;

	bool IsValid() const
	{
		return Root.IsValid();
	}

	const FString& GetSource() const
	{
		return Source;
	}

	/** True when $Viewer is reachable from this expression, including through the lets it uses. */
	LIVEDEBUGVIEWCORE_API bool UsesViewer() const;

private:
	friend class FExpressionAccess;

	TSharedPtr<const FExpressionNode> Root;
	FString Source;
};

/**
 * Text with `{expression}` placeholders, e.g. "{Health|%.0f} hp"; `{{` and `}}` are literal braces.
 * A placeholder exactly matching a column or let name (even one with spaces) uses it.
 */
class FTextTemplate
{
public:
	LIVEDEBUGVIEWCORE_API bool Compile(const FString& InSource, const FCompileScope& Scope, FString& OutError);

	bool Compile(const FString& InSource, const FExpressionScope* Lets, FString& OutError)
	{
		return Compile(InSource, FCompileScope{ Lets }, OutError);
	}

	/** Text over 4096 characters is cut and ends in "...". */
	LIVEDEBUGVIEWCORE_API FString Evaluate(const FEvalContext& Context, FString& OutError) const;

	bool IsEmpty() const
	{
		return Parts.IsEmpty();
	}

	LIVEDEBUGVIEWCORE_API bool UsesViewer() const;

private:
	struct FPart
	{
		FString Literal;
		FExpression Expression;
		FString Format;
	};

	TArray<FPart> Parts;
};

/**
 * Finds a loaded class by full path, or by short name with or without its U/A prefix or a Blueprint _C suffix.
 * @param OutError when not null, receives the candidate paths if a short name matches several non-native classes (which returns null).
 */
LIVEDEBUGVIEWCORE_API UClass* FindClassByName(const FString& Name, FString* OutError = nullptr);

LIVEDEBUGVIEWCORE_API bool IsClassOrSubclassNamed(const UClass* Class, const FString& Name);

/** Expressions may only call functions with no parameters and a return value that are const, not BlueprintCallable with BlueprintPure=false, and not net or exec. */
LIVEDEBUGVIEWCORE_API bool IsCallableFunction(const UFunction* Function);

/** Accepts color names (Red, Green, Orange...), #RRGGBB and #RRGGBBAA. */
LIVEDEBUGVIEWCORE_API bool ParseColor(const FString& Text, FColor& OutColor);

/** Every builtin and $function with its usage, one per line, generated from the registry for help text. */
LIVEDEBUGVIEWCORE_API FString GetExpressionReference();

} // namespace UE::LiveDebugView
