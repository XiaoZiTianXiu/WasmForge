// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CaptureCancellableAsyncResult.h"
#include "Containers/Ticker.h"
#include "UObject/StrongObjectPtr.h"

#include "MetaHumanAnimatorScriptingIdentityTypes.h"

#include "MetaHumanAnimatorScriptingIdentityAsyncResult.generated.h"

class UMetaHumanIdentity;
class UMetaHumanIdentityFace;
struct FPredictiveSolversResult;

/**
 * Shared lifetime and failure handling for the MetaHuman Identity async results. Cancel() and GetProgress() act on the
 * operations that take time: GenerateIdentityRig and PrepareIdentityForPerformance.
 *
 * This carries no result payload of its own, so each concrete result reflects exactly one payload property and the
 * model is never shown a second, empty payload alongside the real one.
 */
//~ Uses Cancel(), GetProgress() and the progress state of UCaptureCancellableAsyncResult, but never Start()/Finish(): that tracking makes engine exit wait on the game thread for the call to finish, and rig generation and preparation finish on the game thread, so the wait would deadlock. The result is rooted for its lifetime instead.
UCLASS(BlueprintType, MinimalAPI)
class UMetaHumanIdentityAsyncResultBase : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:
	/** Internal retained identity for the operation lifetime. */
	UPROPERTY()
	TObjectPtr<UMetaHumanIdentity> Identity;

	/** Retain the identity so it survives until this result completes. */
	void AttachIdentity(UMetaHumanIdentity* InIdentity);

	/** Complete with a classified error string. Safe to call once; later calls are ignored. */
	void Fail(const FString& InError);

protected:
	/** Release the retained identity and this result. */
	virtual void ReleaseRetainedObjects();

	/** Guards against double completion, whether from this tool or from a framework-initiated terminal path. */
	bool bFinished = false;
};

/**
 * Async result envelope for the MetaHuman Identity creation verbs. The framework resolves the complete Value or a
 * terminal classified error within the same model call.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaHumanIdentityMutationAsyncResult : public UMetaHumanIdentityAsyncResultBase
{
	GENERATED_BODY()

public:
	/** Complete mutation result. It is only meaningful on success; terminal failures use the inherited error channel. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity Result")
	FMetaHumanIdentityMutationResult Value;

	/** Complete successfully with the supplied payload. Safe to call once; later calls are ignored. */
	void Complete(FMetaHumanIdentityMutationResult InValue);
};

/**
 * Async result envelope for GenerateIdentityRig.
 *
 * CreateDNAForIdentity dispatches a request to the AutoRig cloud service and returns void. The outcome arrives later
 * on the identity's OnAutoRigServiceFinishedDelegate. This result binds that delegate and settles when it fires.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaHumanIdentityRigAsyncResult : public UMetaHumanIdentityMutationAsyncResult
{
	GENERATED_BODY()

public:
	/**
	 * Bind the identity's AutoRig completion delegate so this result settles when the service replies.
	 *
	 * Call this before dispatching the request. CreateDNAForIdentity can fail its own validation and broadcast the
	 * delegate before it returns, so binding afterwards would miss an immediate failure and leave the result unresolved.
	 */
	void BeginWaitForAutoRig();

protected:
	/** Also unbinds the AutoRig delegate, so no callback runs after this result has settled. */
	virtual void ReleaseRetainedObjects() override;

private:
	/** Settle this result from the AutoRig service reply. */
	void HandleAutoRigServiceFinished(bool bInSuccess);

	/** Settle this result as canceled once Cancel() is called. The service request itself cannot be stopped. */
	bool TickCancel(float InDeltaTime);

	/** Handle of the bound completion delegate, if any. */
	FDelegateHandle AutoRigFinishedHandle;

	/** Canceled: settled, but still retaining the identity until the AutoRig service replies. */
	bool bReleaseOnServiceReply = false;

	/** Polls for Cancel(), which only sets a flag. */
	FTSTicker::FDelegateHandle CancelTickerHandle;
};

/**
 * Async result envelope for PrepareIdentityForPerformance.
 *
 * Predictive solver training runs in the background. This result settles after the trained solvers are applied on the
 * game thread, or with a classified error when training fails or is cancelled. Edits to the identity's rig during
 * training are not detected; the solvers trained from the starting rig are applied.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaHumanIdentityPreparationAsyncResult : public UMetaHumanIdentityMutationAsyncResult
{
	GENERATED_BODY()

public:
	/** Start background solver training for the attached identity's face. Call once, after AttachIdentity. */
	void Start(UMetaHumanIdentityFace* InFace);

protected:
	/** Also cancels the background training if this result is settled before training reports back. */
	virtual void ReleaseRetainedObjects() override;

private:
	//~ Operation state for the training run. It lives no longer than this result; if the result is collected first, its
	//~ callbacks become no-ops. The completion delegate separately keeps the face alive until the engine removes its task.
	struct FPreparationState;
	TSharedPtr<FPreparationState> State;
	FTSTicker::FDelegateHandle TrainingTickerHandle;

	void UpdateTrainingProgress(float InProgress);
	void RequestCancel();
	/** Polls the training's progress, which its callback reports only now and then, and Cancel(), which only sets a flag. */
	bool TickTraining(float InDeltaTime);
	//~ InTrainedFace is the completion delegate's payload; it only keeps the face alive until the engine removes its task.
	void ReceiveTrainingResult(const FPredictiveSolversResult& InResult, TStrongObjectPtr<UMetaHumanIdentityFace> InTrainedFace);
	void FailPreparation(FPreparationState& InState, const TCHAR* InCode, const TCHAR* InMessage, const TCHAR* InRecovery);
};

/**
 * Async result envelope for PromoteAndTrackFrame. The framework resolves the complete FrameValue or a terminal
 * classified error within the same model call.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaHumanIdentityFrameAsyncResult : public UMetaHumanIdentityAsyncResultBase
{
	GENERATED_BODY()

public:
	/** Complete frame promotion and tracking result. It is only meaningful on success. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity Result")
	FMetaHumanIdentityFrameResult Value;

	/** Complete successfully with the supplied frame payload. Safe to call once; later calls are ignored. */
	void CompleteFrame(FMetaHumanIdentityFrameResult InValue);
};
