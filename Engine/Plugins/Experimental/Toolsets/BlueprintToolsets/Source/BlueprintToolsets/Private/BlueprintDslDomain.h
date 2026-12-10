// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Blueprint.h" // complete type: the domain-base template constructs FObjectKey/Cast over it
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslDomainBase.h"
#include "UObject/ObjectKey.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	bool LowerBlueprintForms(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms,
		TArray<FString>& OutWarnings, FGraphDslError& OutError);

	enum class EBpLowerEntryStatus : uint8
	{
		Succeeded,
		NotImplemented,
		Failed,
	};

	// The held nodes each body statement of an entry takes back, keyed by the statement's index among the entry form's items.
	using FBpStatementClaims = TMap<int32, TArray<UEdGraphNode*>>;

	/** Rewrites one entry. With Claims, the rewrite is statement-aligned: each body statement takes its held nodes
	 *  back, nothing is laid out again, and OutCreated receives the nodes the rewrite created without an authored position. */
	EBpLowerEntryStatus LowerEntryBlueprintForms(UObject* Asset, const FString& Scope, const FString& Entry,
		const FDslForm& EntryForm, TArray<FString>& OutWarnings, FGraphDslError& OutError,
		const FBpStatementClaims* Claims = nullptr, TArray<UEdGraphNode*>* OutCreated = nullptr);

	struct FBpMutationScratch
	{
		TArray<FString> Warnings;
		TOptional<TArray<FString>> BeforeCompileErrors;
		TArray<TWeakObjectPtr<UEdGraphNode>> PendingPlacements;
		// Comment boxes a statement-aligned rewrite rebuilt, fitted to their members after placement.
		TArray<TWeakObjectPtr<UEdGraphNode>> PendingBoxFits;
		// Set when the graphs the mutation targets held level actor references before it began.
		TOptional<FGraphDslError> LevelActorRefusal;
		// A function graph a Widget Blueprint's designer binding calls, with its signature before the mutation.
		struct FBoundSignature
		{
			TWeakObjectPtr<UEdGraph> Graph;
			FString FunctionName;
			// The bindings that call it, "<Widget>.<Property>", comma separated.
			FString Bindings;
			FString Signature;
		};
		TArray<FBoundSignature> BoundSignatures;
		// Object paths of the graphs this mutation has lowered entries into, so an anchor delete cannot remove one.
		TSet<FString> WrittenGraphPaths;
	};

	/** Blueprint domain with a conservative granular tier: any operation that cannot preserve
	 *  full lowering semantics returns NotImplemented and rebuilds the entry. */
	class FBlueprintDslDomain : public TGraphDslDomainBase<UBlueprint, FBpMutationScratch>
	{
	public:
		FBlueprintDslDomain();

		// Shared by registration and library entry points.
		static FBlueprintDslDomain& Get();

		virtual const FGraphDslDomainInfo& GetInfo() const override;
		virtual bool Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError) override;
		virtual bool Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult LowerEntry(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& EntryForm, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		/** Rewrites one entry keeping the nodes of its matched statements: each Unchanged or Changed statement takes
		 *  back the nodes its baseline statement was read from, Added statements create theirs beside their
		 *  predecessor, and Removed statements' nodes go. NotImplemented, before any change, when the entry's nodes
		 *  cannot be attributed to its baseline statements. */
		virtual EGraphDslOpResult LowerEntryMatched(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& BaselineEntry,
			const FDslForm& EntryForm, TConstArrayView<FStatementMatch> Matches, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		/** (fn Name :!delete) removes the function graph; (event Name :!delete) removes the
		 *  entry node and its statement subgraph. Post-write verification rejects deletion of
		 *  anything still referenced. */
		virtual EGraphDslDeleteEntry DeleteEntry(UObject* Asset, const FString& Scope, const FString& Head, const FString& Name, FGraphDslError& OutError) override;

		// Granular operations.

		virtual EGraphDslOpResult CreateNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& BindName, const FDslForm& NodeForm, FString& OutNodeId, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult DeleteNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult Connect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult Disconnect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, const FDslForm& Value, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult ClearValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetPosition(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, int32 X, int32 Y, FGraphDslError& OutError) override;
		virtual EGraphDslOpResult SetNote(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Note, FGraphDslError& OutError) override;
		/**
		 * Redraw one entry's boxes from attributed text runs, then run entry-scoped layout.
		 * Returns NotImplemented when attribution is ambiguous or a box spans entries.
		 */
		virtual EGraphDslOpResult ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError) override;

		/** Renders NodeType's live template pins through the shared schema shape. Blueprint node
		 *  types resolve against the asset's palette, so Asset picks the resolution graph. */
		virtual bool GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const override;

		/** Counts OnChanged, OnCompiled, and Modify() events for tracked Blueprints. Mutations
		 *  that trigger none of these signals cannot be detected as stale. */
		virtual uint64 GetChangeCounter(UObject* Asset) const override;

		// Unbind all engine delegates before this module unloads.
		void UnsubscribeAll();

		// Compile after mutation and reject only errors absent from the baseline.
		virtual bool VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError) override;

		// The refusal of Asset's running mutation, or null when it may proceed.
		const FGraphDslError* FindMutationRefusal(const UObject* Asset);

		// The graphs the mutation of Asset in progress has lowered entries into; null outside a mutation.
		TSet<FString>* FindWrittenGraphPaths(const UObject* Asset);

	protected:
		// Capture the verification's compile-error baseline; see VerifyAfterMutation.
		virtual void OnBeginMutation(UBlueprint* Blueprint, const FString& Scope) override;

		// Place unpositioned granular creations before verification.
		virtual void OnEndMutation(UBlueprint* Blueprint, const FString& Scope, bool bSuccess, FBpMutationScratch* Scratch) override;

	private:
		// Change tracking.

		struct FBpChangeHandles
		{
			FDelegateHandle Changed;
			FDelegateHandle Compiled;
		};

		mutable TGraphDslChangeTracker<UBlueprint, FBpChangeHandles> ChangeTracker;

		// True while a net-zero pin probe runs (GetNodeSchema, Raise); its events must not stale sessions.
		mutable bool bSuppressChangeTracking = false;

		void OnBlueprintEvent(UBlueprint* Blueprint) const;
		void OnAnyObjectModified(UObject* Object) const;

		mutable FDelegateHandle ObjectModifiedHandle;

		// The domain is a function-static that outlives the module; after shutdown it must not resubscribe.
		bool bUnsubscribed = false;

		FGraphDslDomainInfo Info;
	};
}
