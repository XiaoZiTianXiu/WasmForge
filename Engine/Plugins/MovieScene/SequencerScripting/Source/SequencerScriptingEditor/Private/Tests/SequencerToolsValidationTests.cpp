// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerTools.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimSequenceLevelSequenceLink.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Exporters/AnimSeqExportOption.h"
#include "Engine/StaticMeshActor.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SequencerScripting::Tests
{
	/** Creates an animation on the SkeletalCube skeleton with three keys on the root bone. */
	UAnimSequence* MakeRootBoneAnimation()
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		USkeleton* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
		if (!Skeleton)
		{
			return nullptr;
		}

		UAnimSequence* Animation = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Animation->SetSkeleton(Skeleton);
		IAnimationDataController& Controller = Animation->GetController();
		Controller.OpenBracket(NSLOCTEXT("SequencerToolsValidationTests", "RootBoneAnimation", "Root bone animation"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(FFrameNumber(2), false);
		const FName RootBone = Skeleton->GetReferenceSkeleton().GetBoneName(0);
		Controller.AddBoneCurve(RootBone, false);
		const TArray<FVector3f> Positions = { FVector3f(0.f, 0.f, 0.f), FVector3f(0.f, 0.f, 10.f), FVector3f(0.f, 0.f, 20.f) };
		const TArray<FQuat4f> Rotations = { FQuat4f::Identity, FQuat4f::Identity, FQuat4f::Identity };
		const TArray<FVector3f> Scales = { FVector3f::OneVector, FVector3f::OneVector, FVector3f::OneVector };
		Controller.SetBoneTrackKeys(RootBone, Positions, Rotations, Scales, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		return Animation;
	}
}

BEGIN_DEFINE_SPEC(FSequencerToolsValidationSpec, "SequencerScripting.SequencerToolsValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> OtherSequence;
	TStrongObjectPtr<UAnimSequence> AnimSequence;
	TStrongObjectPtr<UAnimSeqExportOption> ExportOptions;
END_DEFINE_SPEC(FSequencerToolsValidationSpec)

void FSequencerToolsValidationSpec::Define()
{
	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		OtherSequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		OtherSequence->Initialize();
		AnimSequence.Reset(UE::SequencerScripting::Tests::MakeRootBoneAnimation());
		TestNotNull(TEXT("Root bone animation"), AnimSequence.Get());
		ExportOptions.Reset(NewObject<UAnimSeqExportOption>(GetTransientPackage()));
	});

	AfterEach([this]()
	{
		ExportOptions.Reset();
		AnimSequence.Reset();
		OtherSequence.Reset();
		Sequence.Reset();
	});

	It("rejects an anim sequence link for a binding that is not in the level sequence", [this]()
	{
		if (!AnimSequence)
		{
			return;
		}
		const FMovieSceneBindingProxy MissingBinding(FGuid::NewGuid(), Sequence.Get());
		const FMovieSceneBindingProxy InvalidBinding(FGuid(), Sequence.Get());
		const FMovieSceneBindingProxy ForeignBinding(OtherSequence->GetMovieScene()->AddPossessable(TEXT("Foreign"), AStaticMeshActor::StaticClass()), OtherSequence.Get());

		AddExpectedErrorPlain(TEXT("The binding does not belong to the level sequence"), EAutomationExpectedErrorFlags::Contains, 3);
		for (const FMovieSceneBindingProxy& Binding : { MissingBinding, InvalidBinding, ForeignBinding })
		{
			TestFalse(TEXT("Link rejected"), USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), AnimSequence.Get(), ExportOptions.Get(), Binding));
			TestNull(TEXT("Anim sequence is not linked"), AnimSequence->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
			TestEqual(TEXT("Animation keys unchanged"), AnimSequence->GetDataModel()->GetNumberOfKeys(), 3);
		}
	});

	It("links an anim sequence to a binding in the level sequence", [this]()
	{
		if (!AnimSequence)
		{
			return;
		}
		const FMovieSceneBindingProxy Binding(Sequence->GetMovieScene()->AddPossessable(TEXT("Linked"), AStaticMeshActor::StaticClass()), Sequence.Get());
		TestTrue(TEXT("Link succeeds"), USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), AnimSequence.Get(), ExportOptions.Get(), Binding));

		UAnimSequenceLevelSequenceLink* Link = AnimSequence->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
		if (TestNotNull(TEXT("Anim sequence is linked"), Link))
		{
			TestTrue(TEXT("Link targets the binding"), Link->SkelTrackGuid == Binding.BindingID);
			TestTrue(TEXT("Link targets the level sequence"), Link->ResolveLevelSequence() == Sequence.Get());
		}
		TestEqual(TEXT("Animation keys unchanged"), AnimSequence->GetDataModel()->GetNumberOfKeys(), 3);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
