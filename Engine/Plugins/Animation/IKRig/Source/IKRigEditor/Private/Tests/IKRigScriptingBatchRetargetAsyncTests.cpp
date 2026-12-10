// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimPose.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"

#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargetEvaluationSubsystem.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/FilterBoneOp.h"

#include "IKRigScriptingTestUtils.h"

// RunBatchRetargetAsync is marked UE_EXPERIMENTAL, and these tests call it on purpose
// (after the includes: the macro comes from Core, and a file compiled without a precompiled header has nothing included before this point)
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

// These tests cover UIKRetargetEvaluationSubsystem::RunBatchRetargetAsync, which runs a batch retarget one animation per editor frame and
// completes an awaitable result with the result for each asset. They are latent: each starts a run, waits for it a frame at a time, and then
// checks it. The copies go to a folder mounted only for the test (see FScopedTestMount) and are released before it goes away.

namespace UE::IKRigEditor::Tests::BatchRetargetAsync
{
	// how many editor frames a test waits for a run before it gives up
	constexpr int32 MaxFramesToWait = 600;

	// the folder the copies go to
	static const TCHAR* const TestFolder = TEXT("/IKRigScriptingTests");

	// The refusals and failures, the warnings a batch that runs logs, and the one animation compression logs for a copy of a sequence made in
	// memory, registered as expected so the tests also pass where log warnings are errors. The patterns also apply to the text of a failed
	// assertion, so do not quote a raised message in one.
	inline void ExpectAsyncWarnings(FAutomationTestBase& Test)
	{
		ExpectRefusalWarnings(Test);
		static const TCHAR* const Warnings[] =
		{
			TEXT("RunBatchRetargetAsync: "), TEXT("RunBatchRetargetWithResults: "),
			TEXT("EnsureDependenciesAreLoaded: [ConditionalPostLoad Dependency]"),
			TEXT("No animation curves found for retargeting in Anim Sequence: "),
			TEXT("IKRigNoSuchAsset"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// An animation of the test character with NumKeys keys whose spine bends a little more each key and whose pelvis rises, scaled by Amount so
	// that two animations differ
	inline UAnimSequence* MakeMovingSequence(USkeleton* InSkeleton, const int32 NumKeys, const float Amount)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);

		TArray<FVector3f> PelvisPositions;
		TArray<FVector3f> SpinePositions;
		TArray<FQuat4f> PelvisRotations;
		TArray<FQuat4f> SpineRotations;
		TArray<FVector3f> Scales;
		for (int32 Key = 0; Key < NumKeys; ++Key)
		{
			PelvisPositions.Add(FVector3f(0.0f, 0.0f, 100.0f + Amount * static_cast<float>(Key)));
			SpinePositions.Add(FVector3f(0.0f, 0.0f, 20.0f));
			PelvisRotations.Add(FQuat4f::Identity);
			SpineRotations.Add(FQuat4f(FVector3f::XAxisVector, 0.1f * Amount * static_cast<float>(Key)));
			Scales.Add(FVector3f::OneVector);
		}

		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingBatchRetargetAsyncTests", "MakeMovingSequence", "Create sequence"), false);
		DataController.InitializeModel();
		DataController.SetFrameRate(FFrameRate(30, 1), false);
		DataController.SetNumberOfFrames(NumKeys - 1, false);
		DataController.AddBoneCurve(TEXT("Pelvis"), false);
		DataController.SetBoneTrackKeys(TEXT("Pelvis"), PelvisPositions, PelvisRotations, Scales, false);
		DataController.AddBoneCurve(TEXT("Spine"), false);
		DataController.SetBoneTrackKeys(TEXT("Spine"), SpinePositions, SpineRotations, Scales, false);
		DataController.NotifyPopulated();
		DataController.CloseBracket(false);
		return Sequence;
	}

	// a batch's copy of a sequence in the test folder (another loaded sequence with the same name is not it); null once it is deleted
	inline UAnimSequence* FindCopy(const FString& InCopyName)
	{
		UAnimSequence* Copy = FindObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), TestFolder, *InCopyName, *InCopyName));
		return IsValid(Copy) ? Copy : nullptr;
	}

	// the number of assets the asset registry knows in the test folder, in memory or on disk
	inline int32 CountAssetsInTestFolder()
	{
		TArray<FAssetData> Assets;
		FAssetRegistryModule::GetRegistry().GetAssetsByPath(FName(TestFolder), Assets, true);
		return Assets.Num();
	}

	// lets a copy made by a batch and its package go away with the test, clean, so the editor never offers to save them
	inline void ReleaseCopy(UObject* InCopy)
	{
		if (!InCopy)
		{
			return;
		}
		UPackage* Package = InCopy->GetPackage();
		FAssetRegistryModule::AssetDeleted(InCopy);
		InCopy->ClearFlags(RF_Standalone | RF_Public);
		InCopy->MarkAsGarbage();
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->MarkAsGarbage();
		}
	}

	// What a latent test keeps from the frame it starts a run to the frame it checks it: the folder the copies go to, the characters, the
	// sources and the results. The last command releases the copies, so nothing is left in the folder when it goes away with the state.
	struct FAsyncRunState
	{
		// first, so it goes last
		FScopedTestMount Mount;
		FAlignableRetargeter Fixture;
		TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation;
		TArray<TStrongObjectPtr<UAnimSequence>> Sequences;
		TStrongObjectPtr<UAsyncFunctionResultIKRetargetBatchResults> Result;
		TArray<FString> CopyNames;

		FAsyncRunState()
		{
			Evaluation.Reset(NewObject<UIKRetargetEvaluationSubsystem>(GetTransientPackage(), NAME_None, RF_Transient));
			// a batch that runs makes the target mesh the retarget source of each copy, which the engine refuses (with an ensure) for a
			// transient mesh, and the test meshes are transient
			if (USkeletalMesh* TargetMesh = Fixture.Target.Mesh.Get())
			{
				TargetMesh->ClearFlags(RF_Transient);
			}
		}

		~FAsyncRunState()
		{
			ReleaseCopies();
			if (USkeletalMesh* TargetMesh = Fixture.Target.Mesh.Get())
			{
				TargetMesh->SetFlags(RF_Transient);
			}
		}

		// adds NumSequences moving sequences of NumKeys keys to the sources
		void AddSequences(const int32 NumSequences, const int32 NumKeys)
		{
			for (int32 Index = 0; Index < NumSequences; ++Index)
			{
				Sequences.Emplace(MakeMovingSequence(Fixture.Source.Skeleton.Get(), NumKeys, 1.0f + static_cast<float>(Index)));
			}
		}

		// a batch of the given assets into the test folder, whose copies get InPrefix (remembered, so they are released)
		FIKRetargetBatchOperationInputs MakeInputs(const TArray<FAssetData>& InAssets, const TCHAR* InPrefix)
		{
			FIKRetargetBatchOperationInputs Inputs;
			Inputs.AssetsToRetarget = InAssets;
			Inputs.SourceMesh = Fixture.Source.Mesh.Get();
			Inputs.TargetMesh = Fixture.Target.Mesh.Get();
			Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
			Inputs.TargetPath = TestFolder;
			Inputs.Prefix = InPrefix;
			Inputs.bIncludeReferencedAssets = false;
			for (const TStrongObjectPtr<UAnimSequence>& Sequence : Sequences)
			{
				CopyNames.AddUnique(InPrefix + Sequence->GetName());
			}
			return Inputs;
		}

		// a batch of every source sequence
		FIKRetargetBatchOperationInputs MakeSequenceInputs(const TCHAR* InPrefix)
		{
			TArray<FAssetData> Assets;
			for (const TStrongObjectPtr<UAnimSequence>& Sequence : Sequences)
			{
				Assets.Add(FAssetData(Sequence.Get()));
			}
			return MakeInputs(Assets, InPrefix);
		}

		// the copy of source sequence InIndex the batch with InPrefix made, or null
		UAnimSequence* FindCopyOf(const int32 InIndex, const TCHAR* InPrefix) const
		{
			return Sequences.IsValidIndex(InIndex) && Sequences[InIndex] ? FindCopy(InPrefix + Sequences[InIndex]->GetName()) : nullptr;
		}

		// starts a run inside a script frame, as a Python call arrives, and keeps its result; returns what it raised
		FString Start(const FIKRetargetBatchOperationInputs& InInputs)
		{
			UAsyncFunctionResultIKRetargetBatchResults* Started = nullptr;
			UIKRetargetEvaluationSubsystem* Subsystem = Evaluation.Get();
			const FString Raised = CaptureScriptErrors([&Started, Subsystem, &InInputs]()
			{
				if (Subsystem)
				{
					Started = Subsystem->RunBatchRetargetAsync(InInputs);
				}
			});
			Result.Reset(Started);
			return Raised;
		}

		bool IsComplete() const
		{
			return !Result || Result->bIsComplete;
		}

		void ReleaseCopies()
		{
			// a run that is still going when the test ends is stopped first; it cleans up on its next frame
			if (Result && !Result->bIsComplete)
			{
				Result->SetError(TEXT("The test ended."));
			}
			for (const FString& CopyName : CopyNames)
			{
				ReleaseCopy(FindCopy(CopyName));
			}
		}

		UE_NONCOPYABLE(FAsyncRunState);
	};

	// Waits, a frame at a time, until Predicate is true; fails the test if it is not true within MaxFramesToWait frames, and goes on
	inline void WaitUntil(FAutomationTestBase& Test, const TCHAR* InWhat, TFunction<bool()>&& Predicate)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, What = FString(InWhat), Predicate = MoveTemp(Predicate), Frames = 0]() mutable
		{
			if (Predicate())
			{
				return true;
			}
			if (++Frames > MaxFramesToWait)
			{
				Test.AddError(FString::Printf(TEXT("Waited %d frames for this, in vain: %s"), MaxFramesToWait, *What));
				return true;
			}
			return false;
		}));
	}

	// Waits NumFrames editor frames (latent commands that are done all run in the same frame, so an empty command waits for nothing)
	inline void WaitFrames(const int32 NumFrames)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([NumFrames, Frames = 0]() mutable
		{
			return ++Frames > NumFrames;
		}));
	}

	// runs Func once, in the next latent command
	inline void ThenDo(TFunction<void()>&& Func)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Func = MoveTemp(Func)]()
		{
			Func();
			return true;
		}));
	}

	// Denies writes to InFolder for the scope, as a project that restricts folders does, and allows the test mount's root, so the rest of the
	// mount stays writable in projects that only allow listed folders
	struct FScopedReadOnlyFolder
	{
		static constexpr const TCHAR* Owner = TEXT("IKRigScriptingBatchRetargetAsyncTests");
		FString Folder;

		explicit FScopedReadOnlyFolder(const FString& InFolder)
			: Folder(InFolder)
		{
			const TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddAllowListItem(FName(Owner), FStringView(TestFolder));
			WritableFolders->AddDenyListItem(FName(Owner), FStringView(Folder));
		}

		~FScopedReadOnlyFolder()
		{
			const TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->RemoveDenyListItem(FName(Owner), FStringView(Folder));
			WritableFolders->RemoveAllowListItem(FName(Owner), FStringView(TestFolder));
		}

		UE_NONCOPYABLE(FScopedReadOnlyFolder);
	};

	// True if InError names the function and says InWhat
	inline bool IsAsyncError(const FString& InError, const TCHAR* InWhat)
	{
		return InError.Contains(TEXT("RunBatchRetargetAsync: ")) && InError.Contains(InWhat);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncSucceedsTest, "Animation.IKRig.Scripting.BatchRetargetAsync.Succeeds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAsyncSucceedsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	if (!TestNotNull(TEXT("Retargeter controller"), State->Fixture.Controller) || !State->Fixture.Controller)
	{
		return false;
	}
	constexpr int32 NumSequences = 3;
	State->AddSequences(NumSequences, 8);
	const TCHAR* const Prefix = TEXT("IKRigAsync_");
	const FIKRetargetBatchOperationInputs Inputs = State->MakeSequenceInputs(Prefix);

	const FString Raised = State->Start(Inputs);
	TestRaisedNothing(*this, TEXT("Starting a batch that can run raises nothing"), Raised);
	if (!TestNotNull(TEXT("RunBatchRetargetAsync returns a result"), State->Result.Get()) || !State->Result)
	{
		return false;
	}
	TestFalse(TEXT("The result is not complete when the call returns"), State->Result->bIsComplete);
	TestNull(TEXT("Nothing is duplicated before the first frame"), State->FindCopyOf(0, Prefix));

	// one animation per frame: the run takes at least a frame per animation
	const TSharedRef<int32> FramesToComplete = MakeShared<int32>(0);
	WaitUntil(*this, TEXT("the run to complete"), [State, FramesToComplete]()
	{
		++(*FramesToComplete);
		return State->IsComplete();
	});

	ThenDo([this, State, FramesToComplete, Prefix]()
	{
		UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
		if (!TestNotNull(TEXT("The result"), Result) || !Result)
		{
			return;
		}
		TestTrue(TEXT("The result is complete"), Result->bIsComplete);
		TestTrue(TEXT("The result has no error"), Result->Error.IsEmpty());
		TestTrue(TEXT("The run took a frame or more per animation"), *FramesToComplete >= NumSequences);
		if (!TestEqual(TEXT("One result per sequence"), Result->Value.Num(), NumSequences))
		{
			return;
		}
		for (int32 Index = 0; Index < NumSequences; ++Index)
		{
			const FIKRetargetBatchAssetResult& AssetResult = Result->Value[Index];
			TestTrue(*FString::Printf(TEXT("Result %d is for sequence %d"), Index, Index), AssetResult.SourceAsset == FAssetData(State->Sequences[Index].Get()));
			TestEqual(*FString::Printf(TEXT("Sequence %d is retargeted"), Index), AssetResult.Status, EIKRetargetBatchAssetStatus::Retargeted);
			TestTrue(*FString::Printf(TEXT("Sequence %d has no reason"), Index), AssetResult.Reason.IsEmpty());
			TestTrue(*FString::Printf(TEXT("Sequence %d was requested"), Index), AssetResult.bWasRequested);
			TestEqual(*FString::Printf(TEXT("Sequence %d's copy is in the target path"), Index), AssetResult.RetargetedAsset.PackagePath.ToString(), FString(TestFolder));
			TestEqual(*FString::Printf(TEXT("Sequence %d's copy path is its object path"), Index), AssetResult.RetargetedAssetPath, AssetResult.RetargetedAsset.GetObjectPathString());
			const UAnimSequence* Copy = State->FindCopyOf(Index, Prefix);
			if (TestNotNull(*FString::Printf(TEXT("Sequence %d's copy exists"), Index), Copy) && Copy)
			{
				TestTrue(*FString::Printf(TEXT("Sequence %d's copy is the one the result names"), Index), FAssetData(Copy) == AssetResult.RetargetedAsset);
				TestTrue(*FString::Printf(TEXT("Sequence %d's copy uses the target skeleton"), Index), Copy->GetSkeleton() == State->Fixture.Target.Skeleton.Get());
				TestEqual(*FString::Printf(TEXT("Sequence %d's copy has every frame"), Index), Copy->GetNumberOfSampledKeys(), 8);
			}
			TestTrue(*FString::Printf(TEXT("Sequence %d keeps the source skeleton"), Index), State->Sequences[Index]->GetSkeleton() == State->Fixture.Source.Skeleton.Get());
		}

		// the synchronous function gives the same statuses for the same batch
		FIKRetargetBatchOperationInputs SyncInputs = State->MakeSequenceInputs(TEXT("IKRigSync_"));
		TArray<FIKRetargetBatchAssetResult> SyncResults;
		const FString SyncRaised = CaptureScriptErrors([&SyncResults, &SyncInputs]() { SyncResults = UIKRetargetBatchOperation::RunBatchRetargetWithResults(SyncInputs); });
		TestRaisedNothing(*this, TEXT("RunBatchRetargetWithResults raises nothing for the same batch"), SyncRaised);
		if (TestEqual(TEXT("RunBatchRetargetWithResults has as many results"), SyncResults.Num(), Result->Value.Num()))
		{
			for (int32 Index = 0; Index < SyncResults.Num(); ++Index)
			{
				TestEqual(*FString::Printf(TEXT("Result %d has the status RunBatchRetargetWithResults gives"), Index), Result->Value[Index].Status, SyncResults[Index].Status);
				TestTrue(*FString::Printf(TEXT("Result %d is for the asset RunBatchRetargetWithResults gives"), Index), Result->Value[Index].SourceAsset == SyncResults[Index].SourceAsset);
			}
		}
		State->ReleaseCopies();
	});

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncPerAssetTest, "Animation.IKRig.Scripting.BatchRetargetAsync.ReportsPerAssetSkipAndFailure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAsyncPerAssetTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	if (!TestNotNull(TEXT("Retargeter controller"), State->Fixture.Controller) || !State->Fixture.Controller)
	{
		return false;
	}

	// a sequence that retargets, an asset that is not an animation, an asset that does not exist, and a sequence that is deleted during the
	// run, after its copy is made and before it is retargeted
	State->AddSequences(2, 8);
	const FAssetData Missing(FName(TEXT("/IKRigScriptingTests/IKRigNoSuchAsset")), FName(TestFolder), FName(TEXT("IKRigNoSuchAsset")), UAnimSequence::StaticClass()->GetClassPathName());
	const TCHAR* const Prefix = TEXT("IKRigAsyncPerAsset_");
	const FIKRetargetBatchOperationInputs Inputs = State->MakeInputs(
		{ FAssetData(State->Sequences[0].Get()), FAssetData(State->Fixture.Source.Skeleton.Get()), Missing, FAssetData(State->Sequences[1].Get()) }, Prefix);
	const FAssetData DeletedSourceData(State->Sequences[1].Get());

	const FString Raised = State->Start(Inputs);
	TestRaisedNothing(*this, TEXT("Starting a batch where some assets are left out raises nothing"), Raised);
	if (!TestNotNull(TEXT("RunBatchRetargetAsync returns a result"), State->Result.Get()) || !State->Result)
	{
		return false;
	}

	WaitUntil(*this, TEXT("the copies to be made"), [State, Prefix]() { return State->FindCopyOf(1, Prefix) != nullptr || State->IsComplete(); });
	ThenDo([this, State]()
	{
		TestFalse(TEXT("The run is still going when the copies are made"), State->IsComplete());
		UAnimSequence* Deleted = State->Sequences[1].Get();
		if (TestNotNull(TEXT("The sequence to delete"), Deleted) && Deleted)
		{
			Deleted->MarkAsGarbage();
		}
	});
	WaitUntil(*this, TEXT("the run to complete"), [State]() { return State->IsComplete(); });

	ThenDo([this, State, Prefix, DeletedSourceData, Missing]()
	{
		const UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
		if (!TestNotNull(TEXT("The result"), Result) || !Result)
		{
			return;
		}
		TestTrue(TEXT("A run where some assets are left out or fail has no error"), Result->Error.IsEmpty());
		if (!TestEqual(TEXT("One result per requested asset"), Result->Value.Num(), 4))
		{
			return;
		}
		const TArray<FIKRetargetBatchAssetResult>& Results = Result->Value;
		TestEqual(TEXT("The first sequence is retargeted"), Results[0].Status, EIKRetargetBatchAssetStatus::Retargeted);
		TestNotNull(TEXT("The first sequence's copy exists"), State->FindCopyOf(0, Prefix));

		TestTrue(TEXT("Result 2 is the skeleton"), Results[1].SourceAsset == FAssetData(State->Fixture.Source.Skeleton.Get()));
		TestEqual(TEXT("The skeleton is skipped"), Results[1].Status, EIKRetargetBatchAssetStatus::Skipped);
		TestTrue(TEXT("The skeleton is skipped because it is not an animation"), Results[1].Reason.Contains(TEXT("not an animation asset")));

		TestTrue(TEXT("Result 3 is the missing asset"), Results[2].SourceAsset == Missing);
		TestEqual(TEXT("The missing asset is skipped"), Results[2].Status, EIKRetargetBatchAssetStatus::Skipped);
		TestTrue(TEXT("The missing asset is skipped because it could not be loaded"), Results[2].Reason.Contains(TEXT("could not be loaded")));

		TestTrue(TEXT("Result 4 is the sequence deleted during the run, as it was when the run started"), Results[3].SourceAsset == DeletedSourceData);
		TestEqual(TEXT("The sequence deleted during the run fails"), Results[3].Status, EIKRetargetBatchAssetStatus::Failed);
		TestTrue(TEXT("The sequence deleted during the run fails because it was deleted"), Results[3].Reason.Contains(TEXT("deleted during the run")));
		TestFalse(TEXT("The sequence deleted during the run has no copy"), Results[3].RetargetedAsset.IsValid());
		TestTrue(TEXT("The sequence deleted during the run has no copy path"), Results[3].RetargetedAssetPath.IsEmpty());
		TestNull(TEXT("The copy of the sequence deleted during the run is deleted too"), State->FindCopyOf(1, Prefix));
		State->ReleaseCopies();
	});

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncRefusesTest, "Animation.IKRig.Scripting.BatchRetargetAsync.RefusesWhatTheSyncFunctionRefuses", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAsyncRefusesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	FAsyncRunState State;
	UIKRetargeterController* Controller = State.Fixture.Controller;
	UIKRetargeter* Retargeter = State.Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	State.AddSequences(1, 4);
	const FString ReadOnlyFolder = FString(TestFolder) / TEXT("ReadOnlyAsync");
	const FScopedReadOnlyFolder ReadOnly(ReadOnlyFolder);

	// a retargeter none of whose ops can run (every op disabled), a target path in no content folder, and a folder that is not writable
	struct FRefusalCase
	{
		const TCHAR* Name;
		TFunction<void(FIKRetargetBatchOperationInputs&)> Setup;
		const TCHAR* Reason;
	};
	const FRefusalCase Cases[] =
	{
		{ TEXT("A retargeter that cannot retarget"), [Controller](FIKRetargetBatchOperationInputs&)
			{
				for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
				{
					Controller->SetRetargetOpEnabled(OpIndex, false);
				}
			}, TEXT("cannot retarget anything") },
		{ TEXT("A target path in no content folder"), [](FIKRetargetBatchOperationInputs& Inputs) { Inputs.TargetPath = TEXT("/IKRigNotMounted/Retargeted"); },
			TEXT("is not in any content folder") },
		{ TEXT("A folder that is not writable"), [&ReadOnlyFolder](FIKRetargetBatchOperationInputs& Inputs) { Inputs.TargetPath = ReadOnlyFolder; },
			TEXT("not writable") },
	};

	for (const FRefusalCase& Case : Cases)
	{
		FIKRetargetBatchOperationInputs Inputs = State.MakeSequenceInputs(TEXT("IKRigAsyncRefused_"));
		Case.Setup(Inputs);
		const int32 VersionBefore = Retargeter->GetVersion();
		const int32 AssetsBefore = CountAssetsInTestFolder();

		// the synchronous function refuses it
		TArray<FIKRetargetBatchAssetResult> SyncResults;
		const FString SyncRaised = CaptureScriptErrors([&SyncResults, &Inputs]() { SyncResults = UIKRetargetBatchOperation::RunBatchRetargetWithResults(Inputs); });
		TestTrue(*FString::Printf(TEXT("%s: RunBatchRetargetWithResults refuses it"), Case.Name), SyncRaised.Contains(TEXT("RunBatchRetargetWithResults: ")) && SyncRaised.Contains(Case.Reason));

		// and so does the async one, before anything is duplicated: it raises the same reason and returns a result that already failed with it
		const FString Raised = State.Start(Inputs);
		TestTrue(*FString::Printf(TEXT("%s: RunBatchRetargetAsync raises a script error that names it and gives the reason"), Case.Name), IsAsyncError(Raised, Case.Reason));
		const UAsyncFunctionResultIKRetargetBatchResults* Result = State.Result.Get();
		if (TestNotNull(*FString::Printf(TEXT("%s: RunBatchRetargetAsync returns a result"), Case.Name), Result) && Result)
		{
			TestTrue(*FString::Printf(TEXT("%s: the result is already complete"), Case.Name), Result->bIsComplete);
			TestTrue(*FString::Printf(TEXT("%s: the result's error names the function and gives the reason"), Case.Name), IsAsyncError(Result->Error, Case.Reason));
			TestEqual(*FString::Printf(TEXT("%s: the result has no value"), Case.Name), Result->Value.Num(), 0);
		}
		TestNull(*FString::Printf(TEXT("%s: no copy is made"), Case.Name), State.FindCopyOf(0, TEXT("IKRigAsyncRefused_")));
		TestEqual(*FString::Printf(TEXT("%s: nothing is added to the test folder"), Case.Name), CountAssetsInTestFolder(), AssetsBefore);
		TestEqual(*FString::Printf(TEXT("%s: the retargeter is not touched by the refusal"), Case.Name), Retargeter->GetVersion(), VersionBefore);
	}

	// arguments the batch cannot start with at all: no retargeter, and nothing to retarget
	{
		FIKRetargetBatchOperationInputs Inputs = State.MakeSequenceInputs(TEXT("IKRigAsyncRefused_"));
		Inputs.IKRetargetAsset = nullptr;
		const FString Raised = State.Start(Inputs);
		TestTrue(TEXT("No retargeter: RunBatchRetargetAsync raises a script error that says so"), IsAsyncError(Raised, TEXT("IK Retargeter")));
		TestTrue(TEXT("No retargeter: the result failed"), State.Result && State.Result->bIsComplete && IsAsyncError(State.Result->Error, TEXT("IK Retargeter")));
	}
	{
		FIKRetargetBatchOperationInputs Inputs = State.MakeInputs({}, TEXT("IKRigAsyncRefused_"));
		const FString Raised = State.Start(Inputs);
		TestTrue(TEXT("No assets: RunBatchRetargetAsync raises a script error that says so"), IsAsyncError(Raised, TEXT("no animation assets")));
		TestTrue(TEXT("No assets: the result failed"), State.Result && State.Result->bIsComplete && IsAsyncError(State.Result->Error, TEXT("no animation assets")));
	}
	TestNull(TEXT("No copy is made by any refused call"), State.FindCopyOf(0, TEXT("IKRigAsyncRefused_")));
	TestTrue(TEXT("The source keeps its skeleton"), State.Sequences[0]->GetSkeleton() == State.Fixture.Source.Skeleton.Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncCancelTest, "Animation.IKRig.Scripting.BatchRetargetAsync.CancelLeavesNoAssets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAsyncCancelTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	if (!TestNotNull(TEXT("Retargeter controller"), State->Fixture.Controller) || !State->Fixture.Controller)
	{
		return false;
	}
	State->AddSequences(3, 8);
	const int32 AssetsBefore = CountAssetsInTestFolder();

	// three ways to stop a run: the cancellation token its dispatcher installed (as a tool call has), after the copies are made; completing
	// the result from script (as a Python caller can, with set_error), after the copies are made; and the token, before the first frame
	struct FCancelCase
	{
		const TCHAR* Name;
		const TCHAR* Prefix;
		bool bBeforeFirstFrame;
		bool bWithToken;
	};
	static const FCancelCase Cases[] =
	{
		{ TEXT("Cancelled with the token after the copies are made"), TEXT("IKRigAsyncCancelToken_"), false, true },
		{ TEXT("Completed by the script after the copies are made"), TEXT("IKRigAsyncCancelScript_"), false, false },
		{ TEXT("Cancelled with the token before the first frame"), TEXT("IKRigAsyncCancelEarly_"), true, true },
	};
	const TSharedRef<UE::AsyncFunctionResult::FCancellationSource> Source = MakeShared<UE::AsyncFunctionResult::FCancellationSource>(MakeShared<UE::Tasks::FCancellationToken>());

	for (const FCancelCase& Case : Cases)
	{
		const FString Name = Case.Name;
		const TCHAR* const Prefix = Case.Prefix;
		const bool bWithToken = Case.bWithToken;
		ThenDo([this, State, Source, Name, Prefix, bWithToken, bBeforeFirstFrame = Case.bBeforeFirstFrame]()
		{
			*Source = MakeShared<UE::Tasks::FCancellationToken>();
			const FString Raised = State->Start(State->MakeSequenceInputs(Prefix));
			TestRaisedNothing(*this, *FString::Printf(TEXT("%s: starting the run raises nothing"), *Name), Raised);
			UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
			if (!TestNotNull(*FString::Printf(TEXT("%s: the result"), *Name), Result) || !Result)
			{
				return;
			}
			if (bWithToken)
			{
				UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
				Context.CancellationToken = *Source;
				Result->SetToolCallContext(MoveTemp(Context));
			}
			if (bBeforeFirstFrame)
			{
				(*Source)->Cancel();
			}
		});
		if (!Case.bBeforeFirstFrame)
		{
			WaitUntil(*this, TEXT("the copies to be made"), [State, Prefix]() { return State->FindCopyOf(0, Prefix) != nullptr || State->IsComplete(); });
			ThenDo([this, State, Source, Name, bWithToken]()
			{
				TestFalse(*FString::Printf(TEXT("%s: the run is still going when the copies are made"), *Name), State->IsComplete());
				if (bWithToken)
				{
					(*Source)->Cancel();
				}
				else if (State->Result)
				{
					State->Result->SetError(TEXT("Stopped by the script."));
				}
			});
		}
		WaitUntil(*this, TEXT("the run to stop"), [State]() { return State->IsComplete(); });
		// a run whose result is completed from outside cleans up on its next frame
		WaitFrames(2);
		ThenDo([this, State, Name, Prefix, bWithToken, AssetsBefore]()
		{
			const UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
			if (!TestNotNull(*FString::Printf(TEXT("%s: the result"), *Name), Result) || !Result)
			{
				return;
			}
			TestFalse(*FString::Printf(TEXT("%s: the result has an error"), *Name), Result->Error.IsEmpty());
			if (bWithToken)
			{
				TestTrue(*FString::Printf(TEXT("%s: the error names the function and says the run was cancelled"), *Name), IsAsyncError(Result->Error, TEXT("cancel")));
			}
			TestEqual(*FString::Printf(TEXT("%s: the result has no value"), *Name), Result->Value.Num(), 0);
			for (int32 Index = 0; Index < State->Sequences.Num(); ++Index)
			{
				TestNull(*FString::Printf(TEXT("%s: no copy of sequence %d is left"), *Name, Index), State->FindCopyOf(Index, Prefix));
			}
			TestEqual(*FString::Printf(TEXT("%s: no asset is left in the test folder"), *Name), CountAssetsInTestFolder(), AssetsBefore);
			for (const TStrongObjectPtr<UAnimSequence>& Sequence : State->Sequences)
			{
				TestTrue(*FString::Printf(TEXT("%s: the sources keep their skeleton"), *Name), Sequence->GetSkeleton() == State->Fixture.Source.Skeleton.Get());
			}
		});
	}
	ThenDo([State]() { State->ReleaseCopies(); });

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncMatchesSyncTest, "Animation.IKRig.Scripting.BatchRetargetAsync.MatchesSyncFrameByFrame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAsyncMatchesSyncTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	UIKRetargeterController* Controller = State->Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	// a filter on the spine carries state from frame to frame, and from one animation to the next one the processor retargets
	const int32 FilterOpIndex = Controller->AddRetargetOp(FIKRetargetFilterBoneOp::StaticStruct());
	FIKRetargetFilterBoneOp* FilterOp = static_cast<FIKRetargetFilterBoneOp*>(Controller->GetRetargetOpByIndex(FilterOpIndex));
	if (!TestNotNull(TEXT("A filter bone op was added"), FilterOp) || !FilterOp)
	{
		return false;
	}
	FFilterBoneData FilterSpine;
	FilterSpine.TargetBone.BoneName = TEXT("Spine");
	FilterOp->Settings.BonesToFilter.Add(FilterSpine);

	constexpr int32 NumKeys = 12;
	State->AddSequences(2, NumKeys);
	const TCHAR* const SyncPrefix = TEXT("IKRigFramesSync_");
	const TCHAR* const AsyncPrefix = TEXT("IKRigFramesAsync_");

	// The Retarget Editor points the asset's ops at the running copies of its own processor, and a batch's processor points them at its copies
	// while it runs. Stand in for the editor's copy, and check that both batches point the op back at it once their processor is gone.
	const TSharedRef<FIKRetargetFilterBoneOp> EditorCopy = MakeShared<FIKRetargetFilterBoneOp>();
	FilterOp->EditorInstance = &EditorCopy.Get();
	FilterOp->GetSettings()->EditorInstance = EditorCopy->GetSettings();
	const auto PointsAtEditorCopy = [Controller, FilterOpIndex, EditorCopy]()
	{
		const FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(FilterOpIndex);
		return Op && Op->EditorInstance == &EditorCopy.Get() && Op->GetSettingsConst()->EditorInstance == EditorCopy->GetSettings();
	};

	// the synchronous batch first, then the same batch run asynchronously
	const FIKRetargetBatchOperationInputs SyncInputs = State->MakeSequenceInputs(SyncPrefix);
	TArray<FIKRetargetBatchAssetResult> SyncResults;
	const FString SyncRaised = CaptureScriptErrors([&SyncResults, &SyncInputs]() { SyncResults = UIKRetargetBatchOperation::RunBatchRetargetWithResults(SyncInputs); });
	TestRaisedNothing(*this, TEXT("The synchronous batch raises nothing"), SyncRaised);
	TestEqual(TEXT("The synchronous batch retargets both sequences"), SyncResults.Num(), 2);
	TestTrue(TEXT("The synchronous batch points the op back at the editor's copy"), PointsAtEditorCopy());

	const FString Raised = State->Start(State->MakeSequenceInputs(AsyncPrefix));
	TestRaisedNothing(*this, TEXT("Starting the async batch raises nothing"), Raised);
	WaitUntil(*this, TEXT("the run to complete"), [State]() { return State->IsComplete(); });

	ThenDo([this, PointsAtEditorCopy]()
	{
		TestTrue(TEXT("The async batch points the op back at the editor's copy"), PointsAtEditorCopy());
	});

	ThenDo([this, State, SyncPrefix, AsyncPrefix]()
	{
		const UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
		if (!TestNotNull(TEXT("The result"), Result) || !Result)
		{
			return;
		}
		TestTrue(TEXT("The async batch has no error"), Result->Error.IsEmpty());
		USkeletalMesh* TargetMesh = State->Fixture.Target.Mesh.Get();
		if (!TestNotNull(TEXT("The target mesh"), TargetMesh) || !TargetMesh)
		{
			return;
		}
		FAnimPoseEvaluationOptions Options;
		Options.OptionalSkeletalMesh = TargetMesh;
		Options.bExtractRootMotion = false;
		Options.bIncorporateRootMotionIntoPose = true;

		for (int32 SequenceIndex = 0; SequenceIndex < State->Sequences.Num(); ++SequenceIndex)
		{
			UAnimSequence* SyncCopy = State->FindCopyOf(SequenceIndex, SyncPrefix);
			UAnimSequence* AsyncCopy = State->FindCopyOf(SequenceIndex, AsyncPrefix);
			if (!TestNotNull(*FString::Printf(TEXT("Sequence %d has a synchronous copy"), SequenceIndex), SyncCopy) || !SyncCopy
				|| !TestNotNull(*FString::Printf(TEXT("Sequence %d has an async copy"), SequenceIndex), AsyncCopy) || !AsyncCopy)
			{
				continue;
			}
			const int32 NumFrames = SyncCopy->GetNumberOfSampledKeys();
			TestEqual(*FString::Printf(TEXT("Sequence %d's copies have every frame"), SequenceIndex), NumFrames, NumKeys);
			TestEqual(*FString::Printf(TEXT("Sequence %d's copies have as many frames"), SequenceIndex), AsyncCopy->GetNumberOfSampledKeys(), NumFrames);
			int32 NumBonesCompared = 0;
			double LargestDifference = 0.0;
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				FAnimPose SyncPose;
				FAnimPose AsyncPose;
				UAnimPoseExtensions::GetAnimPoseAtFrame(SyncCopy, FrameIndex, Options, SyncPose);
				UAnimPoseExtensions::GetAnimPoseAtFrame(AsyncCopy, FrameIndex, Options, AsyncPose);
				TArray<FName> BoneNames;
				UAnimPoseExtensions::GetBoneNames(SyncPose, BoneNames);
				for (const FName& BoneName : BoneNames)
				{
					const FTransform SyncBone = UAnimPoseExtensions::GetBonePose(SyncPose, BoneName, EAnimPoseSpaces::Local);
					const FTransform AsyncBone = UAnimPoseExtensions::GetBonePose(AsyncPose, BoneName, EAnimPoseSpaces::Local);
					LargestDifference = FMath::Max(LargestDifference, FVector::Distance(SyncBone.GetLocation(), AsyncBone.GetLocation()));
					LargestDifference = FMath::Max(LargestDifference, static_cast<double>(SyncBone.GetRotation().AngularDistance(AsyncBone.GetRotation())));
					LargestDifference = FMath::Max(LargestDifference, FVector::Distance(SyncBone.GetScale3D(), AsyncBone.GetScale3D()));
					// a NaN would be lost by a later Max, so a transform that is not finite counts as a mismatch
					if (!SyncBone.IsValid() || !AsyncBone.IsValid())
					{
						LargestDifference = TNumericLimits<double>::Max();
					}
					++NumBonesCompared;
				}
			}
			AddInfo(FString::Printf(TEXT("Sequence %d: %d bone transforms compared, largest difference %g"), SequenceIndex, NumBonesCompared, LargestDifference));
			TestTrue(*FString::Printf(TEXT("Sequence %d: every bone of every frame is compared"), SequenceIndex), NumBonesCompared >= NumFrames * 6);
			TestTrue(*FString::Printf(TEXT("Sequence %d: every bone transform of every frame matches the synchronous batch"), SequenceIndex), LargestDifference <= 1.e-4);
		}

		// the animations really move, so matching frames say something
		UAnimSequence* FirstAsyncCopy = State->FindCopyOf(0, AsyncPrefix);
		if (FirstAsyncCopy)
		{
			FAnimPose FirstFrame;
			FAnimPose LastFrame;
			UAnimPoseExtensions::GetAnimPoseAtFrame(FirstAsyncCopy, 0, Options, FirstFrame);
			UAnimPoseExtensions::GetAnimPoseAtFrame(FirstAsyncCopy, FirstAsyncCopy->GetNumberOfSampledKeys() - 1, Options, LastFrame);
			TestTrue(TEXT("The retargeted head moves over the animation"),
				!UAnimPoseExtensions::GetBonePose(FirstFrame, TEXT("Head"), EAnimPoseSpaces::World).GetLocation().Equals(
					UAnimPoseExtensions::GetBonePose(LastFrame, TEXT("Head"), EAnimPoseSpaces::World).GetLocation(), 0.5));
		}
		State->ReleaseCopies();
	});

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncRetargeterDeletedTest, "Animation.IKRig.Scripting.BatchRetargetAsync.RetargeterDeletedMidRunFinishesCleanly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAsyncRetargeterDeletedTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	// two runs: one whose retargeter is edited, then one whose retargeter is deleted, after the copies are made and before the last animation
	// is retargeted. Each stops on its next frame with a reason, and deletes its copies.
	struct FMidRunCase
	{
		const TCHAR* Name;
		const TCHAR* Prefix;
		const TCHAR* Reason;
		bool bDelete;
	};
	static const FMidRunCase Cases[] =
	{
		{ TEXT("Retargeter edited"), TEXT("IKRigAsyncEdited_"), TEXT("edited during the run"), false },
		{ TEXT("Retargeter deleted"), TEXT("IKRigAsyncDeleted_"), TEXT("deleted during the run"), true },
	};

	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	if (!TestNotNull(TEXT("Retargeter controller"), State->Fixture.Controller) || !State->Fixture.Controller)
	{
		return false;
	}
	State->AddSequences(3, 8);
	const TSharedRef<int32> AssetsBefore = MakeShared<int32>(0);

	// Stand in for the Retarget Editor's copy of the first op. An edit during the run changes the retargeter but not its op stack, and no other
	// processor points the op elsewhere here, so the run must point it back at the stand-in when it stops.
	const TSharedRef<FIKRetargetFilterBoneOp> EditorCopy = MakeShared<FIKRetargetFilterBoneOp>();
	const auto PointFirstOpAtEditorCopy = [State, EditorCopy]()
	{
		if (const FIKRetargetOpBase* Op = State->Fixture.Controller->GetRetargetOpByIndex(0))
		{
			Op->EditorInstance = &EditorCopy.Get();
			Op->GetSettingsConst()->EditorInstance = EditorCopy->GetSettings();
		}
	};
	const auto FirstOpPointsAtEditorCopy = [State, EditorCopy]()
	{
		const FIKRetargetOpBase* Op = State->Fixture.Controller->GetRetargetOpByIndex(0);
		return Op && Op->EditorInstance == &EditorCopy.Get() && Op->GetSettingsConst()->EditorInstance == EditorCopy->GetSettings();
	};

	for (const FMidRunCase& Case : Cases)
	{
		const FString Name = Case.Name;
		const TCHAR* const Prefix = Case.Prefix;
		const TCHAR* const Reason = Case.Reason;
		const bool bDelete = Case.bDelete;

		ThenDo([this, State, Name, Prefix, AssetsBefore, bDelete, PointFirstOpAtEditorCopy]()
		{
			if (!bDelete)
			{
				PointFirstOpAtEditorCopy();
			}
			*AssetsBefore = CountAssetsInTestFolder();
			const FString Raised = State->Start(State->MakeSequenceInputs(Prefix));
			TestRaisedNothing(*this, *FString::Printf(TEXT("%s: starting the run raises nothing"), *Name), Raised);
		});
		WaitUntil(*this, TEXT("the copies to be made"), [State, Prefix]() { return State->FindCopyOf(0, Prefix) != nullptr || State->IsComplete(); });
		ThenDo([this, State, Name, bDelete]()
		{
			TestFalse(*FString::Printf(TEXT("%s: the run is still going when the copies are made"), *Name), State->IsComplete());
			UIKRetargeter* Retargeter = State->Fixture.Retargeter.Get();
			UIKRetargeterController* Controller = State->Fixture.Controller;
			if (!TestNotNull(*FString::Printf(TEXT("%s: the retargeter"), *Name), Retargeter) || !Retargeter || !Controller)
			{
				return;
			}
			if (bDelete)
			{
				Retargeter->MarkAsGarbage();
			}
			else
			{
				Controller->SetRetargetOpEnabled(0, false);
			}
		});
		WaitUntil(*this, TEXT("the run to stop"), [State]() { return State->IsComplete(); });
		if (!bDelete)
		{
			ThenDo([this, Name, FirstOpPointsAtEditorCopy]()
			{
				TestTrue(*FString::Printf(TEXT("%s: the run points the first op back at the editor's copy"), *Name), FirstOpPointsAtEditorCopy());
			});
		}
		ThenDo([this, State, Name, Prefix, Reason, AssetsBefore]()
		{
			const UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
			if (!TestNotNull(*FString::Printf(TEXT("%s: the result"), *Name), Result) || !Result)
			{
				return;
			}
			TestTrue(*FString::Printf(TEXT("%s: the result's error names the function and says why the run stopped"), *Name), IsAsyncError(Result->Error, Reason));
			TestTrue(*FString::Printf(TEXT("%s: the result's error names the retargeter"), *Name), Result->Error.Contains(TEXT("IK Retargeter")));
			TestEqual(*FString::Printf(TEXT("%s: the result has no value"), *Name), Result->Value.Num(), 0);
			for (int32 Index = 0; Index < State->Sequences.Num(); ++Index)
			{
				TestNull(*FString::Printf(TEXT("%s: no copy of sequence %d is left"), *Name, Index), State->FindCopyOf(Index, Prefix));
				TestTrue(*FString::Printf(TEXT("%s: sequence %d keeps its skeleton"), *Name, Index), State->Sequences[Index]->GetSkeleton() == State->Fixture.Source.Skeleton.Get());
			}
			TestEqual(*FString::Printf(TEXT("%s: no asset is left in the test folder"), *Name), CountAssetsInTestFolder(), *AssetsBefore);
		});
	}
	ThenDo([State]() { State->ReleaseCopies(); });

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAsyncOneRunPerRetargeterTest, "Animation.IKRig.Scripting.BatchRetargetAsync.RefusesASecondRunOnTheSameRetargeter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigBatchRetargetAsyncOneRunPerRetargeterTest, "Animation.IKRig.Scripting.BatchRetargetAsync.RefusesASecondRunOnTheSameRetargeter", TEXT("[Retargeting]"))

bool FIKRigBatchRetargetAsyncOneRunPerRetargeterTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);

	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	if (!TestNotNull(TEXT("Retargeter controller"), State->Fixture.Controller) || !State->Fixture.Controller)
	{
		return false;
	}
	State->AddSequences(3, 8);

	// Stand in for the Retarget Editor's copy of the first op: the first run must point the op back at it when it ends. A second run that
	// started during the first and ended after it would point the op at the first run's processor instead, which is gone by then.
	const TSharedRef<FIKRetargetFilterBoneOp> EditorCopy = MakeShared<FIKRetargetFilterBoneOp>();
	if (const FIKRetargetOpBase* Op = State->Fixture.Controller->GetRetargetOpByIndex(0))
	{
		Op->EditorInstance = &EditorCopy.Get();
		Op->GetSettingsConst()->EditorInstance = EditorCopy->GetSettings();
	}

	const TCHAR* const FirstPrefix = TEXT("IKRigAsyncFirst_");
	const TCHAR* const SecondPrefix = TEXT("IKRigAsyncSecond_");
	const TCHAR* const ThirdPrefix = TEXT("IKRigAsyncThird_");
	TestRaisedNothing(*this, TEXT("Starting the first run raises nothing"), State->Start(State->MakeSequenceInputs(FirstPrefix)));

	// a second run with the same retargeter, while the first has not finished
	UAsyncFunctionResultIKRetargetBatchResults* Second = nullptr;
	UIKRetargetEvaluationSubsystem* Subsystem = State->Evaluation.Get();
	const FIKRetargetBatchOperationInputs SecondInputs = State->MakeSequenceInputs(SecondPrefix);
	const FString SecondRaised = CaptureScriptErrors([&Second, Subsystem, &SecondInputs]()
	{
		if (Subsystem)
		{
			Second = Subsystem->RunBatchRetargetAsync(SecondInputs);
		}
	});
	TestTrue(TEXT("The second run raises that the first has not finished"), IsAsyncError(SecondRaised, TEXT("has not finished")));
	if (TestNotNull(TEXT("The second run returns a result"), Second) && Second)
	{
		TestTrue(TEXT("The second run's result has already failed"), Second->bIsComplete && IsAsyncError(Second->Error, TEXT("has not finished")));
	}

	WaitUntil(*this, TEXT("the first run to complete"), [State]() { return State->IsComplete(); });
	ThenDo([this, State, EditorCopy, FirstPrefix, SecondPrefix, ThirdPrefix]()
	{
		const UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
		TestTrue(TEXT("The first run succeeds"), Result && Result->Error.IsEmpty() && Result->Value.Num() == State->Sequences.Num());
		TestNotNull(TEXT("The first run made its copies"), State->FindCopyOf(0, FirstPrefix));
		TestNull(TEXT("The second run made no copy"), State->FindCopyOf(0, SecondPrefix));
		const FIKRetargetOpBase* Op = State->Fixture.Controller->GetRetargetOpByIndex(0);
		TestTrue(TEXT("The first op points back at the editor's copy"), Op && Op->EditorInstance == &EditorCopy.Get() && Op->GetSettingsConst()->EditorInstance == EditorCopy->GetSettings());

		// once the first run has finished, the retargeter can run again
		TestRaisedNothing(*this, TEXT("A run after the first has finished raises nothing"), State->Start(State->MakeSequenceInputs(ThirdPrefix)));
	});
	WaitUntil(*this, TEXT("the third run to complete"), [State]() { return State->IsComplete(); });
	ThenDo([this, State]()
	{
		const UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
		TestTrue(TEXT("A run after the first has finished succeeds"), Result && Result->Error.IsEmpty());
		State->ReleaseCopies();
	});

	return true;
}

PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

namespace UE::IKRigEditor::Private
{
	extern bool GFailBatchProcessorForTests;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetNotInitializedTest, "Animation.IKRig.Scripting.BatchRetargetAsync.RetargeterThatCannotInitializeFailsTheRun", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigBatchRetargetNotInitializedTest, "Animation.IKRig.Scripting.BatchRetargetAsync.RetargeterThatCannotInitializeFailsTheRun", TEXT("[Retargeting]"))

bool FIKRigBatchRetargetNotInitializedTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::BatchRetargetAsync;
	ExpectAsyncWarnings(*this);
	AddExpectedMessagePlain(TEXT("RunBatchRetarget: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessagePlain(TEXT("Unable to initialize the IK Retargeter."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	// A batch that passes every check made before anything is duplicated, with a retargeter that then cannot be initialized (no real setup
	// gets there, so the test makes the initialization fail).
	const TSharedRef<FAsyncRunState> State = MakeShared<FAsyncRunState>();
	if (!TestNotNull(TEXT("Retargeter controller"), State->Fixture.Controller) || !State->Fixture.Controller)
	{
		return false;
	}
	State->AddSequences(1, 8);
	const FString RetargeterName = State->Fixture.Retargeter->GetName();
	const FString Expected = TEXT("The IK Retargeter, ") + RetargeterName + TEXT(", could not be initialized");
	UE::IKRigEditor::Private::GFailBatchProcessorForTests = true;

	// both script functions raise and name the retargeter, the asset fails with the reason, and no copy is left
	{
		ON_SCOPE_EXIT { UE::IKRigEditor::Private::GFailBatchProcessorForTests = false; };
		const TCHAR* const SyncPrefix = TEXT("IKRigNotInit_");
		TArray<FAssetData> NewAssets;
		FString Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(State->MakeSequenceInputs(SyncPrefix)); });
		TestTrue(TEXT("RunBatchRetarget raises that the retargeter could not be initialized"), Raised.Contains(TEXT("RunBatchRetarget: ") + Expected));
		TestTrue(TEXT("RunBatchRetarget returns no copies"), NewAssets.IsEmpty());
		TestNull(TEXT("RunBatchRetarget leaves no copy"), State->FindCopyOf(0, SyncPrefix));

		const TCHAR* const ResultsPrefix = TEXT("IKRigNotInitResults_");
		TArray<FIKRetargetBatchAssetResult> Results;
		Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(State->MakeSequenceInputs(ResultsPrefix)); });
		TestTrue(TEXT("RunBatchRetargetWithResults raises that the retargeter could not be initialized"), Raised.Contains(TEXT("RunBatchRetargetWithResults: ") + Expected));
		if (TestEqual(TEXT("RunBatchRetargetWithResults has a result for the sequence"), Results.Num(), 1))
		{
			TestEqual(TEXT("The sequence failed"), Results[0].Status, EIKRetargetBatchAssetStatus::Failed);
			TestTrue(TEXT("Its reason says the retargeter could not be initialized"), Results[0].Reason.Contains(Expected));
			TestTrue(TEXT("It has no copy"), Results[0].RetargetedAssetPath.IsEmpty());
		}
		TestNull(TEXT("RunBatchRetargetWithResults leaves no copy"), State->FindCopyOf(0, ResultsPrefix));
	}

	// the async form fails the same way, with the same reason
	const TCHAR* const AsyncPrefix = TEXT("IKRigNotInitAsync_");
	UE::IKRigEditor::Private::GFailBatchProcessorForTests = true;
	const FString Raised = State->Start(State->MakeSequenceInputs(AsyncPrefix));
	TestRaisedNothing(*this, TEXT("Starting the async run raises nothing"), Raised);
	WaitUntil(*this, TEXT("the async run to complete"), [State]() { return State->IsComplete(); });
	ThenDo([this, State, Expected, AsyncPrefix]()
	{
		UE::IKRigEditor::Private::GFailBatchProcessorForTests = false;
		UAsyncFunctionResultIKRetargetBatchResults* Result = State->Result.Get();
		if (TestNotNull(TEXT("The async result"), Result) && Result)
		{
			TestTrue(TEXT("The async run fails with the same reason"), Result->Error.Contains(Expected));
		}
		TestNull(TEXT("The async run leaves no copy"), State->FindCopyOf(0, AsyncPrefix));
		State->ReleaseCopies();
	});
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
