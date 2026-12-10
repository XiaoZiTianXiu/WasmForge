// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslNames.h"
#include "Math/IntPoint.h"

namespace UE::GraphDsl::Private
{
	// The source node and optional source pin parsed from a reference such as A.Out.
	struct FEdgeRef
	{
		FString SourceNodeName;
		FString SourcePin;

		bool operator==(const FEdgeRef& Other) const
		{
			return SourceNodeName.Equals(Other.SourceNodeName, ESearchCase::CaseSensitive)
				&& SourcePin.Equals(Other.SourcePin, ESearchCase::CaseSensitive);
		}
		bool operator!=(const FEdgeRef& Other) const { return !(*this == Other); }
	};

	/** The independently diffable parts of one node form. bSugar marks syntax that is ambiguous,
	 * repeated, or otherwise unsafe to represent in these maps and therefore requires a rebuild. */
	struct FNodeInfo
	{
		FString Type;
		TMap<FDslName, FDslForm> Baked; // Keyword without ':' -> literal value.
		TMap<FDslName, TArray<FEdgeRef>> Edges; // Destination pin -> ordered sources.
		/** References the planner cannot resolve to local binds, including external names and
		 * unresolved parameters, input pins, or reroutes. They compare verbatim: unchanged references
		 * need no operation, while any change requires a full rebuild. */
		TMap<FDslName, FDslForm> OpaqueEdges;
		/** Pins whose edges were spelled as a (wire ...) list. Dialects may read a bare symbol and a
		 * wire list differently on the same key (a baked property value vs its override pin), so a
		 * spelling change between them must re-lower. */
		TSet<FDslName> WireSpelledPins;
		bool bHasPos = false;
		FIntPoint Pos = FIntPoint::ZeroValue;
		FString Note;
		// Unset means the keyword is absent, which is the same effective state as an explicit false.
		TOptional<bool> Pinned;
		bool bSugar = false;

		// The CreateNode form. References are removed so Connect deltas perform all wiring.
		FDslForm Stripped;
	};

	/** Classifies node arguments as literals or connections. Local bind symbols and supported wire
	 * forms become edges; external names require a full rebuild. Ambiguous or repeated syntax sets
	 * bSugar and requires a rebuild. One key may represent both a literal property and its override pin. */
	FNodeInfo ClassifyNode(
		const FDslForm& NodeForm,
		const FDslForm& BindForm,
		const TSet<FDslName>& Scope,
		const TSet<FDslName>& DanglingRefs,
		const TArray<FString>& ValueFormHeads,
		bool bWireValueForms);

	// Recursively detects references to Names. OutMatched receives the first match for diagnostics.
	bool FormReferencesAnyName(const FDslForm& Form, const TSet<FDslName>& Names, FString* OutMatched = nullptr);

	// Element-wise case-sensitive equality; TArray<FString>::operator== folds case.
	bool CommentLinesEqual(const TArray<FString>& A, const TArray<FString>& B);

	// Case-sensitive equality of comments attached directly to two forms. Does not recurse.
	bool CommentsEqualShallow(const FDslForm& A, const FDslForm& B);

	// Recursive comment equality. Differing shapes compare unequal.
	bool FormCommentsEqual(const FDslForm& A, const FDslForm& B);

	// Full form identity, including metadata and comments at every depth.
	bool FormIdenticalWithComments(const FDslForm& A, const FDslForm& B);

	// Recursive equality of leading comments, which encode comment-box headers.
	bool LeadingCommentsEqual(const FDslForm& A, const FDslForm& B);

	// Recursive equality of trailing comments, which encode node notes.
	bool TrailingCommentsEqual(const FDslForm& A, const FDslForm& B);

	// Duplicate keywords are ambiguous because the incremental reader sees only one occurrence.
	bool HasDuplicateKeyword(const FDslForm& Form, const TCHAR* Keyword);

	// One bind in document order.
	struct FScopeBind
	{
		FDslName Name;
		const FDslForm* Bind = nullptr;
		const FDslForm* Node = nullptr;
	};

	// One domain statement in document order. Statements are paired across a diff by AlignStatements.
	struct FScopeStatement
	{
		const FDslForm* Form = nullptr;
	};

	// The kind of a form in BodyOrder.
	enum class EScopeBodyKind : uint8
	{
		Bind,
		Statement,
	};

	// One side of a scope diff, with case-sensitive bind indexes.
	struct FScopeModel
	{
		TArray<FScopeBind> Binds;
		TArray<FScopeStatement> Statements;
		TMap<FDslName, int32> BindIndex;
		TSet<FDslName> BindNames;

		/** Every body form as (kind, index). Order matters because comment-box headers apply to the
		 * following run of binds. */
		TArray<TPair<EScopeBodyKind, int32>> BodyOrder;

		/** Builds and validates a scope. Exec-statement bodies treat every non-bind form as opaque;
		 * other scopes accept only binds and declared statements. Duplicate binds always fail. */
		static bool Build(const TArray<const FDslForm*>& Forms, const TSet<FDslName>& StatementHeads, bool bExecStatementBodies, FScopeModel& Out, FString& OutReason);

		const FScopeBind* FindBind(const FDslName& Name) const
		{
			const int32* Index = BindIndex.Find(Name);
			return Index != nullptr ? &Binds[*Index] : nullptr;
		}
	};
}
