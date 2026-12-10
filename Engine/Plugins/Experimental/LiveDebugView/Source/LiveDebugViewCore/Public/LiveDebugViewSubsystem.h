// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "LiveDebugTracker.h"
#include "LiveDebugViewResult.h"
#include "LiveDebugViewSpec.h"
#include "Subsystems/WorldSubsystem.h"

#include "LiveDebugViewSubsystem.generated.h"

class ALiveDebugViewReplicator;
class APlayerController;
class FJsonObject;
class UCanvas;

/**
 * Live debug views and trackers for one world: lifecycle, ownership, request dispatch and replication to remote viewers.
 * Evaluates in the authoritative world, or client-local against replicated data when no server world is in the process.
 */
UCLASS(MinimalAPI)
class ULiveDebugViewSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The subsystem that evaluates for ContextWorld: itself unless a client, else this process's server world, else the client. */
	static LIVEDEBUGVIEWCORE_API ULiveDebugViewSubsystem* FindAuthoritative(const UWorld* ContextWorld);

	/** One request operation, as listed by help and the console. */
	struct FOperationInfo
	{
		const TCHAR* Name;

		/** The parameter a single text argument fills, or null when it takes none or several. */
		const TCHAR* ArgumentParam;

		/** Runs on the receiving client instead of being forwarded to the server. */
		bool bClientSide;

		const TCHAR* Usage;
	};

	static LIVEDEBUGVIEWCORE_API TConstArrayView<FOperationInfo> GetOperations();

	/** Operation params from one text argument: ArgumentParam set to it, or the argument itself when it is a JSON object. */
	static LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> MakeOperationParams(const FString& Operation, const FString& Argument);

	/** Whether an agent transport is serving this process; while it is, clients auto-connect to their server. */
	static LIVEDEBUGVIEWCORE_API TDelegate<bool()>& OnIsAgentTransportServing();

	struct FSubmitResult
	{
		enum class EStatus : uint8
		{
			/** Response holds the answer. */
			Done,
			/** Forwarded to the server; collect the answer with get_response PendingId. */
			Pending,
			/** Asking the server for a replicator; send the same request again shortly. */
			Retry
		};

		EStatus Status = EStatus::Done;
		TSharedPtr<FJsonObject> Response;
		int32 PendingId = INDEX_NONE;
	};

	/**
	 * Entry point for local callers: forwards server operations when this is a connected client, otherwise runs them here.
	 * @param bLogForwardedReply  log the server's reply when it arrives.
	 */
	LIVEDEBUGVIEWCORE_API FSubmitResult Submit(const FString& Operation, const FJsonObject& Params, bool bLogForwardedReply = false);

	/** Runs one request. Requester is the forwarding remote player (null if local); what they add is private to them. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> ExecuteRequest(const FString& Operation, const FJsonObject& Params, APlayerController* Requester);

	/** Server: starts replicating to this player. */
	LIVEDEBUGVIEWCORE_API void RequestReplicator(APlayerController* PlayerController);

	/** LiveDebugView.AllowClientRequests: whether players allowed cheats may connect and forward requests. */
	static LIVEDEBUGVIEWCORE_API bool AreClientRequestsAllowed();

	/** Client: asks the server for a replicator. False if there is no local player. */
	LIVEDEBUGVIEWCORE_API bool SendConnectRequest();

	/** Adds or replaces a view by id; the response holds ok, id, errors and a first-evaluation preview. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> AddView(const FString& SpecJson, APlayerController* Requester = nullptr);

	/** Removes the view or tracker with this id. */
	LIVEDEBUGVIEWCORE_API bool RemoveView(const FString& Id);

	/** Removes the requester's private views and trackers, or only the shared ones when Requester is null. */
	LIVEDEBUGVIEWCORE_API void ClearViews(APlayerController* Requester = nullptr);

	/** Lists views and trackers; with a requester, only the ones that player can see. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> ListViews(const APlayerController* Requester = nullptr) const;

	/** Adds or replaces a tracker by id; replacing resets its stats. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> AddTracker(const FString& SpecJson, APlayerController* Requester = nullptr);

	/** Every stat for every row of a tracker, plus totals. Creates the requester's own copy of a shared tracker that uses $Viewer. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> GetStats(const FString& Id, APlayerController* Requester = nullptr);

	/** Evaluates a dataset once without drawing anything. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> Query(const FString& DatasetJson, APlayerController* Requester = nullptr) const;

	/** The first player's pawn, or their view target when they have no pawn. */
	LIVEDEBUGVIEWCORE_API UObject* GetViewer() const;

	/** True when evaluating a network client's replicated world rather than an authoritative one. */
	LIVEDEBUGVIEWCORE_API bool IsClientLocal() const;

	/** Client: results received from the server, drawn alongside any client-local views. */
	void SetReplicatedResult(const FString& Id, UE::LiveDebugView::FViewResult&& Result);
	void RemoveReplicatedResult(const FString& Id);

	/** Client: the replicator the server spawned for this client. Changing it drops results and fails pending requests. */
	void SetLocalReplicator(ALiveDebugViewReplicator* Replicator);

	/** Client: Replicator is ending play; clears the local replicator only if it's still this one. */
	void ReleaseLocalReplicator(const ALiveDebugViewReplicator& Replicator);

	/** Client: whether to use results from Replicator; claims it if there is no local replicator. */
	bool ClaimLocalReplicator(ALiveDebugViewReplicator& Replicator);

	/** Server: whether this player may connect: has a cheat manager or is allowed cheats. */
	static bool IsAllowedLiveDebugView(APlayerController* PlayerController);
	void OnForwardedResponse(int32 RequestId, const FString& ResponseJson);

	//~ Begin UTickableWorldSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override;
	virtual TStatId GetStatId() const override;
	//~ End UTickableWorldSubsystem

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FActiveView
	{
		/** "view:<id>"; views and trackers may share an id. */
		FString Key;
		UE::LiveDebugView::FDebugViewSpec Spec;
		UE::LiveDebugView::FViewResult Result;
		double SecondsUntilEvaluation = 0.0;
		bool bEvaluatedThisTick = false;

		/** Changed since the last replication; sent even while paused. */
		bool bNeedsSend = false;

		/** The viewer Result was evaluated for, so replication can reuse it. */
		TWeakObjectPtr<UObject> EvaluatedViewer;
	};

	struct FActiveTracker
	{
		FActiveTracker(FString InKey, UE::LiveDebugView::FTrackerSpec Spec, double StartTime)
			: Key(MoveTemp(InKey))
			, Tracker(MoveTemp(Spec), StartTime)
		{
		}

		/** "tracker:<id>" */
		FString Key;
		UE::LiveDebugView::FTracker Tracker;

		/** Server: per-remote-viewer copies of a shared tracker that uses $Viewer. */
		TMap<TWeakObjectPtr<APlayerController>, TUniquePtr<UE::LiveDebugView::FTracker>> ViewerTrackers;
	};

	enum class EForwarding : uint8
	{
		Local,
		Forward,
		/** Waiting for the server's replicator; try again shortly. */
		Connecting
	};

	/** Where a request runs. A client asks for a replicator first and falls back to Local (with back-off) if none arrives. */
	EForwarding PrepareForwarding();

	/** Client: sends a request to the server and returns an id to collect the response with. */
	int32 ForwardRequest(const FString& Operation, const FString& ParamsJson);

	/** Client: removes and returns an arrived response, or null while pending. bOutKnown is false for unknown ids. */
	TSharedPtr<FJsonObject> TakeForwardedResponse(int32 RequestId, bool& bOutKnown);

	using FOperationHandler = TSharedRef<FJsonObject> (ULiveDebugViewSubsystem::*)(const FJsonObject& Params, APlayerController* Requester);
	struct FOperation;
	static TConstArrayView<FOperation> GetOperationTable();
	static const FOperation* FindOperation(const FString& Name);

	TSharedRef<FJsonObject> HandleAddView(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleAddTracker(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleQuery(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleFindActors(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleDescribeActor(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleRemoveView(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleClearViews(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleListViews(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleGetStats(const FJsonObject& Params, APlayerController* Requester);
	TSharedRef<FJsonObject> HandleConnect();
	FSubmitResult HandleGetResponse(const FJsonObject& Params, bool bLogForwardedReply);

	void EvaluateView(FActiveView& View) const;
	static UObject* GetViewerFor(APlayerController* PlayerController);
	bool HasRemoteViewers() const;
	void TickViewerTrackers(FActiveTracker& Entry, float DeltaTime);

	/** Drops Entry's per-viewer copies for viewers without a replicator, or all of them once it doesn't need any. */
	void RemoveStaleViewerTrackers(FActiveTracker& Entry);
	bool UsesViewerTrackers(const FActiveTracker& Entry) const;

	/** Entry's tracker for this viewer, created and sampled once if new; null when a new one would exceed the sample budget. */
	UE::LiveDebugView::FTracker* FindOrAddViewerTracker(FActiveTracker& Entry, APlayerController& PlayerController);

	/** Samples every tracker and per-viewer copy may keep, leaving out Excluded. */
	double GetTotalTrackedSamples(const FActiveTracker* Excluded = nullptr) const;
	void SyncReplicators();
	void UpdateReplication(float DeltaTime);
	void DrawCanvas(UCanvas* Canvas, APlayerController* PlayerController);
	bool HasLocalPlayer() const;

	/** Client: true while an agent transport is serving or LiveDebugView.AutoConnect is on. */
	bool WantsAutoConnect() const;
	void PruneCompletedResponses();
	void AddWorldInfo(FJsonObject& Response) const;

	static FString ViewKey(const FString& Id);
	static FString TrackerKey(const FString& Id);

	UObject* GetViewerForKey(const FString& Key) const;
	bool IsVisibleTo(const FString& Key, const APlayerController* PlayerController) const;
	bool IsVisibleLocally(const FString& Key) const;

	/** A remote requester may add to or replace an entry only if it doesn't exist yet or is already theirs. */
	bool CanRequesterClaim(const FString& Key, bool bExists, const APlayerController* Requester) const;

	void RemoveEntry(const FString& Key);
	void RemoveOrphanedPrivateViews();

	void RefreshEntryKeys();

	TArray<TSharedRef<FActiveView>> Views;
	TArray<TSharedRef<FActiveTracker>> Trackers;

	/** Keys of every view and tracker. */
	TSet<FString> EntryKeys;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ALiveDebugViewReplicator>> Replicators;

	TMap<FString, UE::LiveDebugView::FViewResult> ReplicatedResults;

	/** Owners of private views and trackers, by key; replicated only to them, with them as $Viewer. */
	TMap<FString, TWeakObjectPtr<APlayerController>> PrivateOwners;

	TWeakObjectPtr<ALiveDebugViewReplicator> LocalReplicator;

	/** When the client last asked for a replicator (-1: never) and when it may ask again. */
	double ConnectRequestTime = -1.0;
	double NextConnectRetryTime = 0.0;
	double ConnectRetryDelaySeconds = 10.0;
	FString LocalFallbackReason;

	/** Players whose clients asked for a replicator. */
	TArray<TWeakObjectPtr<APlayerController>> RequestedViewers;
	TSet<int32> PendingRequests;

	/** Forwarded requests whose replies are logged on arrival. */
	TSet<int32> LoggedRequests;

	struct FCompletedResponse
	{
		FString Json;
		double ReceivedTime = 0.0;
	};
	/** Uncollected responses; they expire, oldest first past a cap. */
	TMap<int32, FCompletedResponse> CompletedResponses;
	double SecondsUntilReplicatorSync = 0.0;
	double SecondsUntilTrackerSend = 0.0;
	FDelegateHandle DebugDrawHandle;
};
