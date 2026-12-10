// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslDomain.h"

// Shared Lower diagnostics, document routing, and message helpers.
namespace UE::GraphDsl
{
	// Formats names as a comma-separated list in brackets, including brackets for an empty list.
	GRAPHDSL_API FString NameListText(const TArray<FString>& Items);

	// Preserves empty segments unlike FString::ParseIntoArray.
	GRAPHDSL_API TArray<FString> SplitLines(const FString& Text);

	// Canonical warning for a comment group with no following form.
	GRAPHDSL_API FString DanglingCommentWarning(const FDslDanglingComment& Dropped);

	/**
	 * Builds the shared warning for an existing entry omitted from an upsert. What describes the
	 * retained entry in domain-specific terms; Head and Name form the suggested tombstone.
	 */
	inline FString UpsertKeptWarning(const FString& What, const FString& Head, const FString& Name)
	{
		return FString::Printf(
			TEXT("%s is not in the written text; it was kept (writes upsert). Delete it with (%s %s :!delete)."),
			*What, *Head, *Name);
	}

	/**
	 * Collects warnings and records the first Lower failure. WrapForm adds the innermost form once,
	 * SetContextIfEmpty adds its document, and AddItem extends an existing multi-error report.
	 */
	class FLowerDiagnostics
	{
	public:
		FLowerDiagnostics(FGraphDslError& InError, TArray<FString>& InWarnings)
			: Error(InError)
			, Warnings(InWarnings)
		{
		}

		// Appends a non-fatal warning.
		void Warn(FString Message)
		{
			Warnings.Add(MoveTemp(Message));
		}

		// Records the first failure and ignores later ones.
		GRAPHDSL_API void Fail(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& Context = FString(), int32 Line = 0);

		// Attaches schema only when this call records the first failure.
		GRAPHDSL_API void FailWithSchema(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& SchemaText, int32 Line = 0);

		// Ignored before the first failure.
		GRAPHDSL_API void AddItem(FName ErrorCode, const FString& Message, const FString& Context = FString(), int32 Line = 0);

		// True after the first failure has been recorded.
		bool Failed() const
		{
			return !Error.Items.IsEmpty();
		}

		// Wraps the current failure with its innermost form and optional source line.
		GRAPHDSL_API void WrapForm(const FString& FormText, int32 Line = 0);

		// Attributes an existing failure to its document when context is empty.
		GRAPHDSL_API void SetContextIfEmpty(const FString& Context);

	private:
		FGraphDslError& Error;
		TArray<FString>& Warnings;
	};
}

namespace UE::GraphDsl::Forms
{
	// One routed top-level document form.
	struct FDslDocument
	{
		FString Head;
		FString Name;
		const FDslForm* Form = nullptr;
	};

	/** Routes (Head Name ...) forms by case-folded container head and rejects duplicate names.
	 * Dialect-specific name and cardinality rules remain at the call site. */
	GRAPHDSL_API bool PartitionDocuments(const TArray<FDslForm>& Forms,
		const TArray<FString>& ContainerHeads, TArray<FDslDocument>& OutDocuments,
		FGraphDslError& OutError);

	/** As above, but a document for which CanRepeat(Head, Name) holds, for every spelling of its name, may appear more than once; each
	 * occurrence routes as its own document, in text order. For dialects whose graphs can hold several
	 * entries with one identity. */
	GRAPHDSL_API bool PartitionDocuments(const TArray<FDslForm>& Forms,
		const TArray<FString>& ContainerHeads, TFunctionRef<bool(const FString& Head, const FString& Name)> CanRepeat,
		TArray<FDslDocument>& OutDocuments, FGraphDslError& OutError);

	// Matches the single document permitted by a scoped write. Names fold case; RequiredHead does not.
	GRAPHDSL_API const FDslDocument* MatchScopedDocument(const TArray<FDslDocument>& Documents,
		const FString& Scope, const FString& EntryName, const FString& RequiredHead,
		FGraphDslError& OutError);
}
