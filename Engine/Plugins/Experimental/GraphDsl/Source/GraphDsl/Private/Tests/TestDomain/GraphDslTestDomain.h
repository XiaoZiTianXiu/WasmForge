// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslDomain.h"

class UGraphDslTestAsset;

namespace UE::GraphDsl
{
	/** In-memory domain used by service, transaction, and planner tests. It records every operation,
	 * supports deterministic failure injection, and canonicalizes edges as top-level connect forms.
	 * Own-line comment groups define comment boxes over the following run of binds. */
	class FTestGraphDslDomain : public IGraphDslDomain
	{
	public:
		FTestGraphDslDomain();

		/** Shared instance for callbacks that need a long-lived domain. Tests that mutate domain state
		 *  should construct their own instance. */
		static FTestGraphDslDomain& Get();

		virtual const FGraphDslDomainInfo& GetInfo() const override { return Info; }

		virtual bool Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError) override;
		virtual bool Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		virtual bool VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError) override;

		virtual EGraphDslOpResult CreateNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& BindName, const FDslForm& NodeForm, FString& OutNodeId, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult DeleteNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult RenameNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& NewName, FString& OutNewId, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult Connect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult Disconnect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, const FDslForm& Value, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult ClearValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetPosition(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, int32 X, int32 Y, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetNote(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Note, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetNotePinned(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, bool bPinned, FGraphDslError& OutError) override;
		// Rebuilds comment boxes from stamped forms. Unresolved IDs request a complete rebuild.
		virtual EGraphDslOpResult ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError) override;

		virtual void BeginMutation(UObject* Asset, const FString& Scope) override;
		virtual void EndMutation(UObject* Asset, const FString& Scope, bool bSuccess) override;
		virtual void TakeMutationWarnings(UObject* Asset, TArray<FString>& OutWarnings) override;
		// Returns the fixed node schema used by service and planner tests.
		virtual bool GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const override;
		virtual uint64 GetChangeCounter(UObject* Asset) const override;

		// Operations in invocation order.
		TArray<FString> CallLog;

		// Makes the next Lower fail once.
		bool bFailNextLower = false;

		// Makes the next verification fail once.
		bool bFailNextVerify = false;
		int32 VerifyCount = 0;

		// Makes the next post-mutation Raise fail once without affecting pre-mutation reads.
		bool bFailNextRaise = false;

		// Makes every granular operation request a complete rebuild.
		bool bGranularOpsNotImplemented = false;

		// Makes the next SetValue fail once.
		bool bFailNextSetValue = false;

		// Makes the domain use hash-based staleness detection.
		bool bReportNoChangeCounter = false;

		/** Makes each complete Lower assign fresh node IDs instead of deterministic name-derived IDs.
		 * This exercises follow-up edits when rebuilding has replaced every node identity. */
		bool bChurnIdsOnLower = false;
		int32 ChurnCounter = 0;

		// Warnings drained by the next successful Lower.
		TArray<FString> PendingWarnings;

		// Warnings drained by TakeMutationWarnings. Tests may prefill this buffer before mutation.
		TArray<FString> PendingOpWarnings;

	private:
		// Gates injected Raise failures so only post-mutation verification is affected.
		bool bMutatedThisBuild = false;

		FGraphDslDomainInfo Info;

		UGraphDslTestAsset* AsAsset(UObject* Asset) const;
		bool GranularNotImplemented(EGraphDslOpResult& OutResult) const;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
