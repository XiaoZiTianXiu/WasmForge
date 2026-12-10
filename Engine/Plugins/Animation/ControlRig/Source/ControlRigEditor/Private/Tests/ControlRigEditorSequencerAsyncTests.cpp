// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AsyncFunctionResult/AsyncFunctionResultInt.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Animation/AnimSequence.h"
#include "BakingAnimationKeySettings.h"
#include "Editor/TransBuffer.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Sequencer/AnimLayers/AnimLayers.h"
#include "Tasks/Task.h"
#include "Templates/SharedPointer.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::ControlRigEditor::Tests
{
	/** A capture buffer standing in for the one a tool host installs on the call's context. */
	TStrongObjectPtr<UTransBuffer> MakeAsyncCaptureBuffer()
	{
		TStrongObjectPtr<UTransBuffer> Buffer(NewObject<UTransBuffer>(GetTransientPackage()));
		Buffer->Initialize(1 * 1024 * 1024);
		return Buffer;
	}

	/** Installs a context on Result as a tool host does after the call returns. */
	void InstallContext(UAsyncFunctionResult* Result, UTransBuffer* CaptureBuffer, const TOptional<UE::AsyncFunctionResult::FCancellationSource>& Cancellation = {})
	{
		UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
		Context.CaptureBuffer = CaptureBuffer;
		if (Cancellation.IsSet())
		{
			Context.CancellationToken = Cancellation.GetValue();
		}
		Result->SetToolCallContext(MoveTemp(Context));
	}

	/** Waits until every result completes, then runs Verify; reports an error if they have not completed within ten seconds. */
	class FWaitForAsyncResults final : public IAutomationLatentCommand
	{
	public:
		FWaitForAsyncResults(FAutomationTestBase* InTest, TArray<TStrongObjectPtr<UAsyncFunctionResult>> InResults, TFunction<void()> InVerify)
			: Test(InTest)
			, Results(MoveTemp(InResults))
			, Verify(MoveTemp(InVerify))
			, Deadline(FPlatformTime::Seconds() + 10.0)
		{
		}

		virtual bool Update() override
		{
			const bool bAllComplete = Results.FindByPredicate([](const TStrongObjectPtr<UAsyncFunctionResult>& Result) { return !Result->bIsComplete; }) == nullptr;
			if (!bAllComplete && FPlatformTime::Seconds() < Deadline)
			{
				return false;
			}
			if (!bAllComplete)
			{
				Test->AddError(TEXT("Async Control Rig results did not complete within ten seconds."));
			}
			else
			{
				Verify();
			}
			// Releases the fixture captured by Verify, restoring the editor state.
			Verify = nullptr;
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TArray<TStrongObjectPtr<UAsyncFunctionResult>> Results;
		TFunction<void()> Verify;
		double Deadline;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncValidationTest,
	"AI.ControlRigEditorSequencer.Async.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	UControlRigSequencerTransformsAsyncResult* NullSequence = nullptr;
	UAsyncFunctionResultVoid* NoIndices = nullptr;
	UAsyncFunctionResultVoid* InvalidReference = nullptr;
	UAsyncFunctionResultInt* NoBindingSequence = nullptr;
	UAsyncFunctionResultVoid* CountMismatch = nullptr;
	UAsyncFunctionResultVoid* NullActor = nullptr;
	UAsyncFunctionResultVoid* NoControls = nullptr;
	UAsyncFunctionResultVoid* NoFrames = nullptr;
	UAsyncFunctionResultVoid* NullControlRig = nullptr;
	UAsyncFunctionResultVoid* NullInvertedPoseSequence = nullptr;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &NullSequence, &NoIndices, &InvalidReference, &NoBindingSequence, &CountMismatch, &NullActor, &NoControls,
		&NoFrames, &NullControlRig, &NullInvertedPoseSequence]()
	{
		NullInvertedPoseSequence = UControlRigSequencerEditorLibrary::BakeInvertedPoseAsync(nullptr, Fixture.ControlRig);
		NullSequence = UControlRigSequencerEditorLibrary::GetControlRigWorldTransformsAsync(nullptr, Fixture.ControlRig, Fixture.ControlName, { FFrameNumber(0) });
		NoIndices = UControlRigSequencerEditorLibrary::MergeAnimLayersWithSettingsAsync({}, FMergeAnimLayerSettings());
		InvalidReference = UControlRigSequencerEditorLibrary::BakeToControlRigFromReferenceAsync(Fixture.World, Fixture.Sequence.Get(), FControlRigAssetStrongReference(),
			nullptr, false, 0.001f, Fixture.Binding);
		NoBindingSequence = UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequencesAsync(FMovieSceneBindingProxy());
		CountMismatch = UControlRigSequencerEditorLibrary::SetActorWorldTransformsAsync(Fixture.Sequence.Get(), Fixture.Actor.Get(), { FFrameNumber(0) }, {});
		NullActor = UControlRigSequencerEditorLibrary::SetActorWorldTransformsAsync(Fixture.Sequence.Get(), nullptr, { FFrameNumber(0) }, { FTransform::Identity });
		NoControls = UControlRigSequencerEditorLibrary::TransformControlsAboutPivotAsync(Fixture.Sequence.Get(), Fixture.ControlRig, {}, { FFrameNumber(0) },
			FTransform::Identity, FControlRigSnapperSelection(), FTransform::Identity);
		NoFrames = UControlRigSequencerEditorLibrary::TransformControlsAboutPivotAsync(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, {},
			FTransform::Identity, FControlRigSnapperSelection(), FTransform::Identity);
		NullControlRig = UControlRigSequencerEditorLibrary::TransformControlsAboutPivotAsync(Fixture.Sequence.Get(), nullptr, { Fixture.ControlName }, { FFrameNumber(0) },
			FTransform::Identity, FControlRigSnapperSelection(), FTransform::Identity);
	});
	TestEqual(TEXT("Async validation fails the result instead of raising"), Errors.Num(), 0);

	for (const TPair<UAsyncFunctionResult*, const TCHAR*>& Case : {
		TPair<UAsyncFunctionResult*, const TCHAR*>(NullSequence, TEXT("GetControlRigWorldTransformsAsync: The level sequence is null")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NoIndices, TEXT("MergeAnimLayersWithSettingsAsync: No anim layer indices were given")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(InvalidReference, TEXT("BakeToControlRigFromReferenceAsync: The Control Rig reference is not valid")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NoBindingSequence, TEXT("RebakeLinkedAnimSequencesAsync: The binding has no level sequence")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(CountMismatch, TEXT("SetActorWorldTransformsAsync: 1 frames and 0 world transforms were given; the counts must match")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NullActor, TEXT("SetActorWorldTransformsAsync: The actor is null")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NoControls, TEXT("TransformControlsAboutPivotAsync: ControlNames and Frames must not be empty")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NoFrames, TEXT("TransformControlsAboutPivotAsync: ControlNames and Frames must not be empty")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NullControlRig, TEXT("TransformControlsAboutPivotAsync: The Control Rig is null")),
		TPair<UAsyncFunctionResult*, const TCHAR*>(NullInvertedPoseSequence, TEXT("BakeInvertedPoseAsync: The level sequence is null")) })
	{
		if (TestNotNull(FString::Printf(TEXT("A result is returned for '%s'"), Case.Value), Case.Key))
		{
			TestTrue(FString::Printf(TEXT("Invalid input completes the result immediately: %s"), Case.Value), Case.Key->bIsComplete);
			TestTrue(FString::Printf(TEXT("The result carries the error '%s'"), Case.Value), Case.Key->Error.Contains(Case.Value));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncReadTest,
	"AI.ControlRigEditorSequencer.Async.Read",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncReadTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TSharedRef<FControlRigSequenceFixture> Fixture = MakeShared<FControlRigSequenceFixture>();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture->IsValid()))
	{
		return false;
	}

	const TArray<FFrameNumber> Frames = { FFrameNumber(0), FFrameNumber(5) };
	TArray<FTransform> ExpectedWorld;
	TArray<FArrayOfRigControlTransforms> ExpectedLocal;
	TStrongObjectPtr<UControlRigSequencerTransformsAsyncResult> WorldRead;
	TStrongObjectPtr<UControlRigSequencerControlTransformsAsyncResult> Local;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Frames, &ExpectedWorld, &ExpectedLocal, &WorldRead, &Local]()
	{
		ExpectedWorld = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture->Sequence.Get(), Fixture->ControlRig, Fixture->ControlName, Frames);
		ExpectedLocal = UControlRigSequencerEditorLibrary::BatchGetControlTransforms(Fixture->Sequence.Get(), Fixture->ControlRig, { Fixture->ControlName }, Frames,
			EControlRigTransformSpace::Local);
		WorldRead.Reset(UControlRigSequencerEditorLibrary::GetControlRigWorldTransformsAsync(Fixture->Sequence.Get(), Fixture->ControlRig, Fixture->ControlName, Frames));
		Local.Reset(UControlRigSequencerEditorLibrary::BatchGetControlTransformsAsync(Fixture->Sequence.Get(), Fixture->ControlRig, { Fixture->ControlName }, Frames,
			EControlRigTransformSpace::Local));
	});
	TestEqual(TEXT("Synchronous reads and async starts raise nothing"), Errors.Num(), 0);
	if (!TestEqual(TEXT("The synchronous world read returns one transform per frame"), ExpectedWorld.Num(), Frames.Num())
		|| !TestTrue(TEXT("The async reads start pending"), WorldRead.IsValid() && Local.IsValid() && !WorldRead->bIsComplete && !Local->bIsComplete))
	{
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForAsyncResults(this, { TStrongObjectPtr<UAsyncFunctionResult>(WorldRead.Get()), TStrongObjectPtr<UAsyncFunctionResult>(Local.Get()) },
		[this, Fixture, WorldRead, Local, ExpectedWorld, ExpectedLocal]()
	{
		TestTrue(TEXT("The async world read succeeds"), WorldRead->Error.IsEmpty());
		TestTrue(TEXT("The async local read succeeds"), Local->Error.IsEmpty());
		if (TestEqual(TEXT("The async world read returns one transform per frame"), WorldRead->Value.Num(), ExpectedWorld.Num()))
		{
			for (int32 Index = 0; Index < ExpectedWorld.Num(); ++Index)
			{
				TestTrue(FString::Printf(TEXT("World transform %d matches the synchronous read"), Index), WorldRead->Value[Index].Equals(ExpectedWorld[Index], UE_KINDA_SMALL_NUMBER));
			}
		}
		if (TestEqual(TEXT("The async local read returns one entry per control"), Local->Value.Num(), ExpectedLocal.Num()) && ExpectedLocal.Num() == 1)
		{
			TestEqual(TEXT("The async local read names the control"), Local->Value[0].ControlName, ExpectedLocal[0].ControlName);
			if (TestEqual(TEXT("The async local read returns one transform per frame"), Local->Value[0].Transforms.Num(), ExpectedLocal[0].Transforms.Num()))
			{
				for (int32 Index = 0; Index < ExpectedLocal[0].Transforms.Num(); ++Index)
				{
					TestTrue(FString::Printf(TEXT("Local transform %d matches the synchronous read"), Index),
						Local->Value[0].Transforms[Index].Equals(ExpectedLocal[0].Transforms[Index], UE_KINDA_SMALL_NUMBER));
				}
			}
		}
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncEditTest,
	"AI.ControlRigEditorSequencer.Async.Edit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TSharedRef<FControlRigSequenceFixture> Fixture = MakeShared<FControlRigSequenceFixture>();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture->IsValid()))
	{
		return false;
	}

	const TArray<FString> SetupErrors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture->ControlRig, { Fixture->ControlName });
		UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
	});
	TestEqual(TEXT("Adding an anim layer raises nothing"), SetupErrors.Num(), 0);
	if (!TestEqual(TEXT("The track has a base section and a layer section before the collapse"), Fixture->Track->GetAllSections().Num(), 2))
	{
		return false;
	}

	TStrongObjectPtr<UTransBuffer> CollapseBuffer = MakeAsyncCaptureBuffer();
	TStrongObjectPtr<UTransBuffer> FailedBuffer = MakeAsyncCaptureBuffer();
	const int32 EditorQueueLength = GEditor->Trans->GetQueueLength();
	TStrongObjectPtr<UAsyncFunctionResultVoid> Collapse;
	TStrongObjectPtr<UAsyncFunctionResultVoid> Failed;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Collapse, &Failed]()
	{
		Collapse.Reset(UControlRigSequencerEditorLibrary::CollapseControlRigAnimLayersWithSettingsAsync(Fixture->Sequence.Get(), Fixture->Track, FBakingAnimationKeySettings()));
		Failed.Reset(UControlRigSequencerEditorLibrary::BakeControlRigSpaceAsync(Fixture->Sequence.Get(), Fixture->ControlRig, {}, FRigSpacePickerBakeSettings()));
	});
	TestEqual(TEXT("Starting the async edits raises nothing"), Errors.Num(), 0);
	if (!TestTrue(TEXT("The async edits start pending"), Collapse.IsValid() && Failed.IsValid() && !Collapse->bIsComplete && !Failed->bIsComplete))
	{
		return false;
	}
	InstallContext(Collapse.Get(), CollapseBuffer.Get());
	InstallContext(Failed.Get(), FailedBuffer.Get());

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForAsyncResults(this, { TStrongObjectPtr<UAsyncFunctionResult>(Collapse.Get()), TStrongObjectPtr<UAsyncFunctionResult>(Failed.Get()) },
		[this, Fixture, Collapse, Failed, CollapseBuffer, FailedBuffer, EditorQueueLength]()
	{
		TestTrue(TEXT("The async collapse succeeds"), Collapse->Error.IsEmpty());
		TestEqual(TEXT("The collapse merges the layer into the base section"), Fixture->Track->GetAllSections().Num(), 1);
		TestTrue(TEXT("The collapse is captured in the call's undo buffer"), CollapseBuffer->GetQueueLength() > 0);
		TestEqual(TEXT("The editor undo buffer is unchanged"), GEditor->Trans->GetQueueLength(), EditorQueueLength);
		TestFalse(TEXT("No capture step is left open"), GEditor->Trans == static_cast<UTransactor*>(CollapseBuffer.Get()));
		TestTrue(TEXT("A deferred failure carries the synchronous function's error"), Failed->Error.Contains(TEXT("BakeControlRigSpace: InControlNames is empty")));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncDestroyedInputTest,
	"AI.ControlRigEditorSequencer.Async.DestroyedInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncDestroyedInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TSharedRef<FControlRigSequenceFixture> Fixture = MakeShared<FControlRigSequenceFixture>();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture->IsValid()))
	{
		return false;
	}

	AActor* DestroyedActor = Fixture->World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("An actor to destroy spawns"), DestroyedActor))
	{
		return false;
	}
	TStrongObjectPtr<UControlRigSequencerTransformsAsyncResult> Read;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Read, DestroyedActor]()
	{
		Read.Reset(UControlRigSequencerEditorLibrary::GetActorWorldTransformsAsync(Fixture->Sequence.Get(), DestroyedActor, { FFrameNumber(0) }));
	});
	Fixture->World->DestroyActor(DestroyedActor);
	TestEqual(TEXT("Starting the async read raises nothing"), Errors.Num(), 0);
	if (!TestTrue(TEXT("The async read starts pending"), Read.IsValid() && !Read->bIsComplete))
	{
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForAsyncResults(this, { TStrongObjectPtr<UAsyncFunctionResult>(Read.Get()) }, [this, Fixture, Read]()
	{
		TestTrue(TEXT("An input destroyed before the work runs fails the result"),
			Read->Error.Contains(TEXT("GetActorWorldTransformsAsync: An input was destroyed before the operation ran")));
		TestEqual(TEXT("The failed read returns no value"), Read->Value.Num(), 0);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncCancelTest,
	"AI.ControlRigEditorSequencer.Async.Cancel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncCancelTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TSharedRef<FControlRigSequenceFixture> Fixture = MakeShared<FControlRigSequenceFixture>();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture->IsValid()))
	{
		return false;
	}

	TStrongObjectPtr<UTransBuffer> CanceledBuffer = MakeAsyncCaptureBuffer();
	TStrongObjectPtr<UAsyncFunctionResultVoid> Canceled;
	TStrongObjectPtr<UControlRigSequencerTransformsAsyncResult> CanceledRead;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Canceled, &CanceledRead]()
	{
		Canceled.Reset(UControlRigSequencerEditorLibrary::CollapseControlRigAnimLayersWithSettingsAsync(Fixture->Sequence.Get(), Fixture->Track, FBakingAnimationKeySettings()));
		CanceledRead.Reset(UControlRigSequencerEditorLibrary::GetControlRigWorldTransformsAsync(Fixture->Sequence.Get(), Fixture->ControlRig, Fixture->ControlName, { FFrameNumber(0) }));
	});
	TestEqual(TEXT("Starting the async calls raises nothing"), Errors.Num(), 0);
	if (!TestTrue(TEXT("The async calls start pending"), Canceled.IsValid() && CanceledRead.IsValid() && !Canceled->bIsComplete && !CanceledRead->bIsComplete))
	{
		return false;
	}
	UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
	InstallContext(Canceled.Get(), CanceledBuffer.Get(), Source);
	InstallContext(CanceledRead.Get(), nullptr, Source);
	Source->Cancel();

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForAsyncResults(this, { TStrongObjectPtr<UAsyncFunctionResult>(Canceled.Get()), TStrongObjectPtr<UAsyncFunctionResult>(CanceledRead.Get()) },
		[this, Fixture, Canceled, CanceledRead, CanceledBuffer]()
	{
		TestTrue(TEXT("A canceled edit fails as canceled"), Canceled->Error.Contains(TEXT("canceled")));
		TestEqual(TEXT("A canceled edit captures nothing"), CanceledBuffer->GetQueueLength(), 0);
		TestTrue(TEXT("A canceled read fails as canceled"), CanceledRead->Error.Contains(TEXT("canceled")));
		TestEqual(TEXT("A canceled read returns no value"), CanceledRead->Value.Num(), 0);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncWorldEditsTest,
	"AI.ControlRigEditorSequencer.Async.WorldEditsAndRebake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncWorldEditsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TSharedRef<FControlRigSequenceFixture> Fixture = MakeShared<FControlRigSequenceFixture>();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture->IsValid()))
	{
		return false;
	}
	TSharedRef<FBoundSkeletalCube> Cube = MakeShared<FBoundSkeletalCube>(*Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	if (!TestTrue(TEXT("A second skeletal mesh actor is bound"), Cube->IsValid()))
	{
		return false;
	}
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s/AsyncRebake"), *FGuid::NewGuid().ToString()));
	TStrongObjectPtr<UAnimSequence> Anim(NewObject<UAnimSequence>(Package, TEXT("AsyncRebake"), RF_Public | RF_Standalone | RF_Transactional));
	ULevelSequence* Sequence = Fixture->Sequence.Get();
	const FTransform ControlBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, Fixture->ControlRig, Fixture->ControlName, FFrameNumber(0));
	const TArray<FTransform> ActorTargets = { FTransform(FRotator(0.0, 30.0, 0.0), FVector(50.0, 20.0, 10.0)), FTransform(FRotator(10.0, 60.0, 0.0), FVector(80.0, -20.0, 30.0)) };
	const FTransform Delta(FVector(10.0, 0.0, 0.0));
	const TArray<FString> SetupErrors = CaptureScriptErrors([this, &Fixture, &Anim]()
	{
		TestTrue(TEXT("Exporting with a link succeeds"), UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(Anim.Get(), nullptr, Fixture->Binding, true));
	});
	TestEqual(TEXT("Linking an anim sequence raises nothing"), SetupErrors.Num(), 0);

	TStrongObjectPtr<UAsyncFunctionResultVoid> ActorSet;
	TStrongObjectPtr<UAsyncFunctionResultVoid> Pivot;
	TStrongObjectPtr<UAsyncFunctionResultInt> Rebake;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Cube, &ActorSet, &Pivot, &Rebake, Sequence, &ActorTargets, &Delta]()
	{
		ActorSet.Reset(UControlRigSequencerEditorLibrary::SetActorWorldTransformsAsync(Sequence, Cube->Actor.Get(), { FFrameNumber(0), FFrameNumber(10) }, ActorTargets));
		Pivot.Reset(UControlRigSequencerEditorLibrary::TransformControlsAboutPivotAsync(Sequence, Fixture->ControlRig, { Fixture->ControlName }, { FFrameNumber(0) },
			Delta, FControlRigSnapperSelection(), FTransform::Identity));
		Rebake.Reset(UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequencesAsync(Fixture->Binding));
	});
	TestEqual(TEXT("Starting the async edits raises nothing"), Errors.Num(), 0);
	if (!TestTrue(TEXT("The async edits start pending"), ActorSet.IsValid() && Pivot.IsValid() && Rebake.IsValid()
		&& !ActorSet->bIsComplete && !Pivot->bIsComplete && !Rebake->bIsComplete))
	{
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForAsyncResults(this,
		{ TStrongObjectPtr<UAsyncFunctionResult>(ActorSet.Get()), TStrongObjectPtr<UAsyncFunctionResult>(Pivot.Get()), TStrongObjectPtr<UAsyncFunctionResult>(Rebake.Get()) },
		[this, Fixture, Cube, Anim, ActorSet, Pivot, Rebake, Sequence, ControlBefore, ActorTargets, Delta]()
	{
		TestTrue(TEXT("The async actor world set succeeds"), ActorSet->Error.IsEmpty());
		for (int32 Index = 0; Index < ActorTargets.Num(); ++Index)
		{
			const int32 Frame = Index * 10;
			const FTransform World = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Sequence, Cube->Actor.Get(), FFrameNumber(Frame));
			TestTrue(FString::Printf(TEXT("The actor reaches its world transform at frame %d"), Frame),
				World.GetLocation().Equals(ActorTargets[Index].GetLocation(), 0.1) && World.GetRotation().Equals(ActorTargets[Index].GetRotation(), 1.e-3));
		}
		TestTrue(TEXT("The async pivot succeeds"), Pivot->Error.IsEmpty());
		const FTransform ControlAfter = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, Fixture->ControlRig, Fixture->ControlName, FFrameNumber(0));
		TestTrue(TEXT("The pivot moves the control by the delta"), ControlAfter.GetLocation().Equals(ControlBefore.GetLocation() + Delta.GetLocation(), 0.1));
		TestTrue(TEXT("The async rebake succeeds"), Rebake->Error.IsEmpty());
		TestEqual(TEXT("The async rebake reports one re-baked Anim Sequence"), Rebake->Value, 1);
		UControlRigSequencerEditorLibrary::DeleteLinkedAnimSequence(Fixture->Binding);
		Anim->ClearFlags(RF_Public | RF_Standalone);
		Anim->GetPackage()->SetDirtyFlag(false);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAsyncWorldEditsDestroyedInputTest,
	"AI.ControlRigEditorSequencer.Async.WorldEditsDestroyedInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAsyncWorldEditsDestroyedInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TSharedRef<FControlRigSequenceFixture> Fixture = MakeShared<FControlRigSequenceFixture>();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture->IsValid()))
	{
		return false;
	}
	AActor* DestroyedActor = Fixture->World->SpawnActor<AActor>();
	AActor* DestroyedPivot = Fixture->World->SpawnActor<AActor>();
	if (!TestTrue(TEXT("Actors to destroy spawn"), DestroyedActor && DestroyedPivot))
	{
		return false;
	}
	FControlRigSnapperSelection PivotObject;
	PivotObject.Actors.AddDefaulted_GetRef().Actor = DestroyedPivot;
	TStrongObjectPtr<UAsyncFunctionResultVoid> ActorSet;
	TStrongObjectPtr<UAsyncFunctionResultVoid> Pivot;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &ActorSet, &Pivot, DestroyedActor, &PivotObject]()
	{
		ActorSet.Reset(UControlRigSequencerEditorLibrary::SetActorWorldTransformsAsync(Fixture->Sequence.Get(), DestroyedActor, { FFrameNumber(0) }, { FTransform::Identity }));
		Pivot.Reset(UControlRigSequencerEditorLibrary::TransformControlsAboutPivotAsync(Fixture->Sequence.Get(), Fixture->ControlRig, { Fixture->ControlName }, { FFrameNumber(0) },
			FTransform(FVector(10.0, 0.0, 0.0)), PivotObject, FTransform::Identity));
	});
	Fixture->World->DestroyActor(DestroyedActor);
	Fixture->World->DestroyActor(DestroyedPivot);
	TestEqual(TEXT("Starting the async edits raises nothing"), Errors.Num(), 0);
	if (!TestTrue(TEXT("The async edits start pending"), ActorSet.IsValid() && Pivot.IsValid() && !ActorSet->bIsComplete && !Pivot->bIsComplete))
	{
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForAsyncResults(this, { TStrongObjectPtr<UAsyncFunctionResult>(ActorSet.Get()), TStrongObjectPtr<UAsyncFunctionResult>(Pivot.Get()) },
		[this, Fixture, ActorSet, Pivot]()
	{
		TestTrue(TEXT("A destroyed actor fails the actor world set"), ActorSet->Error.Contains(TEXT("SetActorWorldTransformsAsync: An input was destroyed before the operation ran")));
		TestTrue(TEXT("A destroyed pivot actor fails the pivot"), Pivot->Error.Contains(TEXT("TransformControlsAboutPivotAsync: An input was destroyed before the operation ran")));
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
