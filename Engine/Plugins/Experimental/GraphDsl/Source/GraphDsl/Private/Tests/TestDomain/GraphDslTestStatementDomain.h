// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslStatementMatch.h"

class UGraphDslTestAsset;
struct FTestDslEntry;

namespace UE::GraphDsl
{
	/**
	 * In-memory executable-body domain for statement-matching tests. Entries are
	 * (event|fn Name signature... statement...), where each statement is a (Type :key value ...) node
	 * and consecutive statements are chained by then->exec edges in text order. Signature sections are
	 * stored verbatim. Every created node gets a fresh serial ID, so a rebuild shows as changed IDs.
	 * It opts into bStatementMatching and implements LowerEntryMatched with granular bookkeeping.
	 */
	class FTestStatementGraphDslDomain : public IGraphDslDomain
	{
	public:
		FTestStatementGraphDslDomain();

		virtual const FGraphDslDomainInfo& GetInfo() const override { return Info; }

		virtual bool Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError) override;
		virtual bool Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult LowerEntry(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& EntryForm, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult LowerEntryMatched(
			UObject* Asset,
			const FGraphDslOpContext& Ctx,
			const FDslForm& BaselineEntry,
			const FDslForm& EntryForm,
			TConstArrayView<FStatementMatch> Matches,
			TArray<FString>& OutWarnings,
			FGraphDslError& OutError) override;
		virtual EGraphDslDeleteEntry DeleteEntry(UObject* Asset, const FString& Scope, const FString& Head, const FString& Name, FGraphDslError& OutError) override;
		// Statements carry no comment boxes, so there is nothing to rebuild.
		virtual EGraphDslOpResult ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError) override;
		// Fails unless every entry's edges are exactly the chain through its nodes in order.
		virtual bool VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError) override;
		virtual uint64 GetChangeCounter(UObject* Asset) const override;

		/** Mutations in invocation order. Entry-scoped lines end in " @<head> <name>"; a whole-document
		 *  Lower logs "Lower". Reads are not logged. */
		TArray<FString> CallLog;

		// Successful LowerEntryMatched calls, and the matches the last one received.
		int32 MatchedLowerCount = 0;
		TArray<FStatementMatch> LastMatches;

	private:
		bool LowerEntryForm(const FDslForm& Form, FTestDslEntry& OutEntry, FGraphDslError& OutError);
		FString NextNodeId();

		FGraphDslDomainInfo Info;
		int32 NodeSerial = 0;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
