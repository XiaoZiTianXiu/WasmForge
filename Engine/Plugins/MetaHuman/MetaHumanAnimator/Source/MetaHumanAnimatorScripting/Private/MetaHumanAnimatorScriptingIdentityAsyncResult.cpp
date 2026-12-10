// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingIdentityAsyncResult.h"

#include "MetaHumanAnimatorScriptingIdentityInternal.h"
#include "MetaHumanIdentity.h"
#include "MetaHumanIdentityParts.h"
#include "MetaHumanPredictiveSolversTask.h"
#include "MetaHumanConfig.h"
#include "MetaHumanFaceAnimationSolver.h"
#include "MetaHumanFaceFittingSolver.h"
#include "MetaHumanFaceTrackerInterface.h"
#include "AsyncFunctionResultEditor/ScopedCaptureStep.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Features/IModularFeatures.h"
#include "HAL/PlatformProcess.h"
#include "UObject/StrongObjectPtr.h"
#include "CaptureProgressNotifier.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanAnimatorScriptingIdentityAsyncResult)

void UMetaHumanIdentityAsyncResultBase::AttachIdentity(UMetaHumanIdentity* InIdentity)
{
	// Root the result until completion; its reflected Identity reference retains the asset without changing
	// root ownership held by another caller.
	AddToRoot();
	Identity = InIdentity;
}

void UMetaHumanIdentityAsyncResultBase::ReleaseRetainedObjects()
{
	Identity = nullptr;
	RemoveFromRoot();
}

void UMetaHumanIdentityMutationAsyncResult::Complete(FMetaHumanIdentityMutationResult InValue)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;

	MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	ReleaseRetainedObjects();
}

void UMetaHumanIdentityAsyncResultBase::Fail(const FString& InError)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;

	SetError(InError);
	ReleaseRetainedObjects();
}

void UMetaHumanIdentityFrameAsyncResult::CompleteFrame(FMetaHumanIdentityFrameResult InValue)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;

	MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	ReleaseRetainedObjects();
}

void UMetaHumanIdentityRigAsyncResult::BeginWaitForAutoRig()
{
	AutoRigFinishedHandle = Identity->OnAutoRigServiceFinishedDelegate.AddUObject(this, &UMetaHumanIdentityRigAsyncResult::HandleAutoRigServiceFinished);
	CancelTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMetaHumanIdentityRigAsyncResult::TickCancel), 0.1f);
}

bool UMetaHumanIdentityRigAsyncResult::TickCancel(float InDeltaTime)
{
	if (!bFinished && ShouldCancel())
	{
		// The call settles now, but the service request cannot be stopped and its callbacks use the identity, so the
		// identity stays retained, and this result bound, until the service replies.
		bFinished = true;
		bReleaseOnServiceReply = true;
		SetError(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("Canceled"),
			TEXT("Stopped waiting for the rig. The AutoRig service request itself cannot be stopped, so if it still succeeds the identity gets the rig anyway."),
			TEXT("Call InspectIdentity before retrying: if AutoRigged is satisfied, do not generate the rig again.")));
	}
	return !bFinished;
}

void UMetaHumanIdentityRigAsyncResult::ReleaseRetainedObjects()
{
	// Unbound first, so no callback can observe a result that has already settled.
	if (AutoRigFinishedHandle.IsValid() && IsValid(Identity))
	{
		Identity->OnAutoRigServiceFinishedDelegate.Remove(AutoRigFinishedHandle);
	}
	AutoRigFinishedHandle.Reset();
	FTSTicker::RemoveTicker(CancelTickerHandle);
	CancelTickerHandle.Reset();

	UMetaHumanIdentityAsyncResultBase::ReleaseRetainedObjects();
}

void UMetaHumanIdentityRigAsyncResult::HandleAutoRigServiceFinished(bool bInSuccess)
{
	if (bFinished)
	{
		if (bReleaseOnServiceReply)
		{
			bReleaseOnServiceReply = false;
			ReleaseRetainedObjects();
		}
		return;
	}

	if (!IsValid(Identity))
	{
		Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:IdentityDiscarded"),
			TEXT("The identity was destroyed while the AutoRig request was in flight."),
			TEXT("Reload the identity asset and retry. Do not delete the asset while a tool call is in flight.")));
		return;
	}

	if (!bInSuccess)
	{
		Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("ServiceError:AutoRigFailed"),
			TEXT("The AutoRig service did not return a rig for this identity."),
			TEXT("Check the editor log for the service response. Confirm the user's MetaHuman session is still valid and that the conformed face is well formed, then retry.")));
		return;
	}

	UMetaHumanIdentityFace* Face = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	if (Face == nullptr)
	{
		Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NoFacePart"),
			TEXT("The identity's Face component was removed while the AutoRig request was in flight."),
			TEXT("Reload the identity asset and retry.")));
		return;
	}

	Identity->MarkPackageDirty();

	Complete(UE::MetaHumanAnimatorScripting::Private::MakeMutationResult(Identity, Identity->GetPathName()));
}


#define LOCTEXT_NAMESPACE "MetaHumanAnimatorScriptingIdentityPreparation"

struct UMetaHumanIdentityPreparationAsyncResult::FPreparationState
{
	FPreparationState(UMetaHumanIdentity* InIdentity, UMetaHumanIdentityFace* InFace)
		: Identity(InIdentity)
		, Face(InFace)
		, RigComponent(InFace->RigComponent.Get())
		, RigMesh(IsValid(RigComponent.Get()) ? RigComponent->GetSkeletalMeshAsset() : nullptr)
	{
	}

	bool CanReadConfiguration() const
	{
		return IsValid(Identity.Get()) && IsValid(Face.Get()) && IsValid(RigComponent.Get()) && IsValid(RigMesh.Get())
			&& Face->bIsAutoRigged && Face->RigComponent == RigComponent.Get()
			&& RigComponent->GetSkeletalMeshAsset() == RigMesh.Get()
			&& IsValid(Face->DefaultSolver.Get())
			&& IsValid(Face->DefaultSolver->FaceAnimationSolver.Get())
			&& IsValid(Face->DefaultSolver->PredictiveSolver.Get());
	}

	TStrongObjectPtr<UMetaHumanIdentity> Identity;
	TStrongObjectPtr<UMetaHumanIdentityFace> Face;
	TStrongObjectPtr<USkeletalMeshComponent> RigComponent;
	TStrongObjectPtr<USkeletalMesh> RigMesh;
	TSharedPtr<FCaptureProgressNotifier> Notifier;
	bool bCancelRequested = false;
};

void UMetaHumanIdentityPreparationAsyncResult::Start(UMetaHumanIdentityFace* InFace)
{
	check(IsInGameThread());
	check(!State.IsValid());
	State = MakeShared<FPreparationState>(Identity.Get(), InFace);

	if (State->Identity->IsAutoRiggingInProgress())
	{
		TSharedPtr<FPreparationState> Rejected = MoveTemp(State);
		FailPreparation(*Rejected, TEXT("InvalidState:AutoRiggingAlreadyRunning"),
			TEXT("A rig request for this identity is still in flight with the AutoRig service."),
			TEXT("Wait for rig generation to finish, then retry."));
		return;
	}

	if (!FPlatformProcess::SupportsMultithreading()
		|| !IModularFeatures::Get().IsModularFeatureAvailable(IPredictiveSolverInterface::GetModularFeatureName()))
	{
		TSharedPtr<FPreparationState> Rejected = MoveTemp(State);
		FailPreparation(*Rejected, TEXT("Unsupported:PredictiveSolver"),
			TEXT("Predictive solver training is unavailable in this editor. It needs multithreading and the Depth Processing plugin."),
			TEXT("Enable the Depth Processing plugin, restart the editor, then retry."));
		return;
	}

	if (!State->CanReadConfiguration())
	{
		TSharedPtr<FPreparationState> Rejected = MoveTemp(State);
		FailPreparation(*Rejected, TEXT("InvalidState:SolverConfiguration"),
			TEXT("The identity's rig or solver configuration could not be read, so training cannot start."),
			TEXT("Regenerate the rig with GenerateIdentityRig, then retry."));
		return;
	}

	FOnPredictiveSolversProgress OnProgress = FOnPredictiveSolversProgress::CreateUObject(
		this, &UMetaHumanIdentityPreparationAsyncResult::UpdateTrainingProgress);
	// The engine's completion wrapper uses the face through a raw pointer after this delegate runs, and the task stores
	// this delegate until the task is removed. The face payload keeps it alive for that whole interval even if this
	// result settles early and is collected.
	FOnPredictiveSolversCompleted OnPreparingCompleted = FOnPredictiveSolversCompleted::CreateUObject(
		this, &UMetaHumanIdentityPreparationAsyncResult::ReceiveTrainingResult, TStrongObjectPtr<UMetaHumanIdentityFace>(InFace));

	if (!InFace->RunAsyncPredictiveSolverTraining(MoveTemp(OnProgress), MoveTemp(OnPreparingCompleted)))
	{
		TSharedPtr<FPreparationState> Rejected = MoveTemp(State);
		FailPreparation(*Rejected, TEXT("TrainingFailed"), TEXT("Predictive solver training could not be started."),
			TEXT("Wait for any existing preparation to finish, check the editor log, and regenerate the rig with GenerateIdentityRig if it reports missing DNA, then retry."));
		return;
	}

	FCaptureProgressNotifier::FButtonInfo CancelButton;
	CancelButton.Text = LOCTEXT("Cancel", "Cancel Process");
	CancelButton.Delegate = FSimpleDelegate::CreateUObject(this, &UMetaHumanIdentityPreparationAsyncResult::RequestCancel);
	FCaptureProgressNotifier::FFormatConfig Format;
	Format.ProgressRatioFormat = LOCTEXT("Progress", "Training: {0}%");
	State->Notifier = FCaptureProgressNotifier::Attach(
		FText::Format(LOCTEXT("Preparing", "Preparing {0} for Performance"), FText::FromString(State->Identity->GetName())),
		MoveTemp(CancelButton), Format);
	State->Notifier->SetTotal(100.0f);
	TrainingTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMetaHumanIdentityPreparationAsyncResult::TickTraining), 0.1f);
}

bool UMetaHumanIdentityPreparationAsyncResult::TickTraining(float InDeltaTime)
{
	if (!State.IsValid() || State->bCancelRequested || !State->Face.IsValid())
	{
		return State.IsValid();
	}

	float TrainingProgress = 0.0f;
	if (State->Face->PollAsyncPredictiveSolverTrainingProgress(TrainingProgress))
	{
		UpdateTrainingProgress(TrainingProgress);
	}
	if (ShouldCancel())
	{
		RequestCancel();
	}
	return true;
}

void UMetaHumanIdentityPreparationAsyncResult::ReleaseRetainedObjects()
{
	if (State.IsValid())
	{
		RequestCancel();
	}
	FTSTicker::RemoveTicker(TrainingTickerHandle);
	TrainingTickerHandle.Reset();

	Super::ReleaseRetainedObjects();
}

void UMetaHumanIdentityPreparationAsyncResult::UpdateTrainingProgress(float InProgress)
{
	check(IsInGameThread());
	if (State.IsValid() && !State->bCancelRequested)
	{
		GetProgressState()->Raise(InProgress);
		if (State->Notifier)
		{
			State->Notifier->UpdateProgress(FMath::Clamp(InProgress, 0.0f, 1.0f) * 100.0f);
		}
	}
}

void UMetaHumanIdentityPreparationAsyncResult::RequestCancel()
{
	check(IsInGameThread());
	if (!State.IsValid() || State->bCancelRequested || !State->Face.IsValid())
	{
		return;
	}

	State->bCancelRequested = true;
	State->Face->CancelAsyncPredictiveSolverTraining();
	if (State->Notifier)
	{
		State->Notifier->SetTitle(LOCTEXT("Cancelling", "Cancelling preparation..."));
	}
}

void UMetaHumanIdentityPreparationAsyncResult::ReceiveTrainingResult(const FPredictiveSolversResult& InResult,
	TStrongObjectPtr<UMetaHumanIdentityFace> InTrainedFace)
{
	check(IsInGameThread());
	if (!State.IsValid())
	{
		return;
	}
	// Runs inside the engine completion wrapper, which removes its task after this returns.
	TSharedPtr<FPreparationState> Finished = MoveTemp(State);

	// Settled elsewhere while training ran: release without applying results or reporting a second outcome. The
	// notifier settles its toast as abandoned when the state is destroyed.
	if (bFinished || bIsComplete)
	{
		if (!bFinished)
		{
			bFinished = true;
			ReleaseRetainedObjects();
		}
		return;
	}

	FPreparationState& Op = *Finished;
	if (!IsValid(Op.Identity.Get()) || !IsValid(Op.Face.Get()))
	{
		FailPreparation(Op, TEXT("InvalidState:IdentityDiscarded"),
			TEXT("The identity was destroyed during preparation. No trained solver results were applied."),
			TEXT("Reload the identity asset and retry. Do not delete the asset while a tool call is in flight."));
		return;
	}
	if (Op.Identity->FindPartOfClass<UMetaHumanIdentityFace>() != Op.Face.Get())
	{
		FailPreparation(Op, TEXT("InvalidState:IdentityDiscarded"),
			TEXT("The identity's Face was removed during preparation. No trained solver results were applied."),
			TEXT("Re-create the Face, then retry. Do not remove the Face while a tool call is in flight."));
		return;
	}
	Op.bCancelRequested |= Op.Face->IsAsyncPredictiveSolverTrainingCancelling();
	if (Op.bCancelRequested || ShouldCancel())
	{
		FailPreparation(Op, TEXT("Canceled"), TEXT("Preparation was cancelled. No trained solver results were applied."),
			TEXT("Retry preparation when the editor is available and you want to continue."));
		return;
	}
	const FPredictiveSolversResult& Trained = InResult;
	if (!Trained.bSuccess)
	{
		FailPreparation(Op, TEXT("TrainingFailed"), TEXT("Predictive solver training did not produce the required solver data."),
			TEXT("Check the editor log and the identity's rig and solver configuration, then retry."));
		return;
	}

	{
		UE::AsyncFunctionResult::FScopedCaptureStep ScopedStep(this);
		Op.Identity->Modify();
		Op.Face->Modify();
		Op.Face->SetPredictiveSolvers(Trained.PredictiveSolvers);
		Op.Face->SetPredictiveWithoutTeethSolver(Trained.PredictiveWithoutTeethSolver);
		Op.Identity->MarkPackageDirty();
	}
	GetProgressState()->Set(1.0f);
	if (Op.Notifier)
	{
		Op.Notifier->UpdateProgress(100.0f);
		Op.Notifier->FinishSuccess(LOCTEXT("Completed", "Preparing for Performance completed."));
	}
	Complete(UE::MetaHumanAnimatorScripting::Private::MakeMutationResult(Op.Identity.Get(), Op.Identity->GetPathName()));
}

void UMetaHumanIdentityPreparationAsyncResult::FailPreparation(FPreparationState& InState, const TCHAR* InCode,
	const TCHAR* InMessage, const TCHAR* InRecovery)
{
	if (InState.Notifier)
	{
		InState.Notifier->FinishFailure(FText::FromString(InMessage));
	}
	Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(InCode, InMessage, InRecovery));
}

#undef LOCTEXT_NAMESPACE
