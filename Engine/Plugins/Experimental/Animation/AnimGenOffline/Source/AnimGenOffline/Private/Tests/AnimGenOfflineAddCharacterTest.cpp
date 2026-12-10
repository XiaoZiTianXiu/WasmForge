// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineTestFixtures.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineSplineActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "MovieSceneFolder.h"
#include "MovieScenePossessable.h"
#include "MovieSceneTrack.h"
#include "Selection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "AnimGenOfflineMenuActions.h"
#include "ControlRig.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "Rigs/RigHierarchy.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Templates/Function.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Tests/AutomationCommon.h"

namespace UE::AnimGenOffline::Tests
{
	// One character mesh shipped with the plugin, paired with the shipped rig that fits it. An empty rig path
	// makes the layered Control Rig setup fall back to an FK rig built from the mesh.
	struct FAddCharacterMeshCase
	{
		const TCHAR* Name;
		const TCHAR* MeshPath;
		const TCHAR* ControlRigPath;
		bool bTestIndividualFeatures = false;
	};

	static const FAddCharacterMeshCase AddCharacterMeshCases[] =
	{
		{ TEXT("UEFN_Mannequin"), TestAssetPaths::UEFNMannequinMesh, TEXT("") },
		{ TEXT("Manny"), TestAssetPaths::MannyMesh, TestAssetPaths::MannequinBodyControlRig, true },
		{ TEXT("Quinn"), TestAssetPaths::QuinnMesh, TestAssetPaths::MannequinBodyControlRig },
		{ TEXT("UE4_Mannequin"), TestAssetPaths::UE4MannequinMesh, TEXT("") },
	};

	// One combination of the feature check boxes in the Add Character dialog.
	struct FAddCharacterFeatureCase
	{
		const TCHAR* Name;
		bool bCreateSpline;
		bool bAddTransformTrack;
		bool bSetupLayeredControlRig;
	};

	// Each feature alone, all features together, and no features cover every pair of checkbox states.
	static const FAddCharacterFeatureCase AddCharacterFeatureCases[] =
	{
		{ TEXT("SplineTransformRig"), true, true, true },
		{ TEXT("SplineOnly"), true, false, false },
		{ TEXT("TransformOnly"), false, true, false },
		{ TEXT("RigOnly"), false, false, true },
		{ TEXT("NoFeatures"), false, false, false },
	};

	struct FAddCharacterLoopState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FGuid MainActorBinding;
		TWeakObjectPtr<ULevelSequence> ClosedSequence;
		TWeakPtr<ISequencer> ClosedSequencer;
		TWeakObjectPtr<AActor> ClosedCharacter;
		TWeakObjectPtr<AAnimGenOfflineSplineActor> ClosedSpline;
		bool bCanCheckRig = false;
		int32 NumCompletedCases = 0;
	};

	// A requested rig is ready once its track carries a rig instance with controls. Without a requested rig there
	// is nothing to wait for, so a few evaluations just give a rig that should never appear the chance to show up.
	static bool IsControlRigCheckReady(const FAddCharacterLoopState& State, bool bExpectRig, int32 NumPolls)
	{
		constexpr int32 NumSettleEvaluations = 3;
		if (!State.bCanCheckRig || !State.Sequence.IsValid())
		{
			return true;
		}
		const TSharedPtr<ISequencer> Sequencer = State.Sequence->GetSequencer();
		if (!Sequencer.IsValid())
		{
			return true;
		}
		Sequencer->ForceEvaluate();
		if (!bExpectRig)
		{
			return NumPolls >= NumSettleEvaluations;
		}
		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, State.MainActorBinding, ControlRigTracks);
		for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
		{
			if (ControlRigTrack == nullptr)
			{
				continue;
			}
			if (!FAnimGenOfflineControlRigAuthoring::IsManagedTrack(ControlRigTrack))
			{
				continue;
			}
			const UControlRig* ControlRig = ControlRigTrack->GetControlRig();
			const URigHierarchy* Hierarchy = ControlRig != nullptr ? ControlRig->GetHierarchy() : nullptr;
			if (Hierarchy != nullptr && !Hierarchy->GetControlElements().IsEmpty())
			{
				return true;
			}
		}
		return false;
	}

	// The asset editor releases the sequence over the following frames, so the next case opens a clean Sequencer.
	static bool IsLevelSequenceClosed(int32)
	{
		return ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() == nullptr;
	}
} // namespace UE::AnimGenOffline::Tests

// Verify all shipped meshes with every feature enabled and disabled, plus individual features on Manny.
// Check mesh, generator, spline, transform, rig, and cleanup behavior across 11 isolated setups.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAddCharacterTest, "Animation.AnimGenOffline.Core.Sequencer.AddCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAddCharacterTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;

	const TSharedRef<FAddCharacterLoopState> State = MakeShared<FAddCharacterLoopState>();
	for (const FAddCharacterMeshCase& MeshCase : AddCharacterMeshCases)
	{
		for (const FAddCharacterFeatureCase& FeatureCase : AddCharacterFeatureCases)
		{
			const bool bAllEnabled = FeatureCase.bCreateSpline && FeatureCase.bAddTransformTrack && FeatureCase.bSetupLayeredControlRig;
			const bool bAllDisabled = !FeatureCase.bCreateSpline && !FeatureCase.bAddTransformTrack && !FeatureCase.bSetupLayeredControlRig;
			if (!MeshCase.bTestIndividualFeatures && !bAllEnabled && !bAllDisabled)
			{
				continue;
			}
			const FString CaseName = FString::Printf(TEXT("%s.%s"), MeshCase.Name, FeatureCase.Name);
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, MeshCase, FeatureCase, CaseName]()
				{
					PushContext(CaseName);
					ON_SCOPE_EXIT
					{
						PopContext();
					};
					AddInfo(FString::Printf(TEXT("Checking character setup: %s"), *CaseName));
					State->bCanCheckRig = false;
					State->Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(
						FString::Printf(TEXT("LS_AddCharacter_%s_%s"), MeshCase.Name, FeatureCase.Name));
					if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), State->Sequence->IsOpen()))
					{
						return true;
					}

					// No generator is selected, so the generated animation section must remain unassigned.
					FAnimGenOfflineAddCharacterOptions Options;
					Options.CharacterFavoriteId = FName("Tests.CharacterFavorite");
					Options.SkeletalMeshPath = FSoftObjectPath(MeshCase.MeshPath);
					Options.ControlRigAssetPath = FSoftObjectPath(MeshCase.ControlRigPath);
					Options.ForwardRetargeterPath =
						FSoftObjectPath(TEXT("/AnimGenOffline/Tests/RTG_TestForward.RTG_TestForward"));
					Options.ReverseRetargeterPath =
						FSoftObjectPath(TEXT("/AnimGenOffline/Tests/RTG_TestReverse.RTG_TestReverse"));
					Options.bCreateSpline = FeatureCase.bCreateSpline;
					Options.bAddTransformTrack = FeatureCase.bAddTransformTrack;
					Options.bSetupLayeredControlRig = FeatureCase.bSetupLayeredControlRig;

					FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
					if (!TestTrue(TEXT("Add Character succeeds"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
					{
						return true;
					}
					TestTrue(TEXT("Add Character reports a complete character"), Creation.IsValid());
					UAnimGenOfflineGeneratorSection* GeneratorSection = Creation.GeneratorSection.Get();
					if (!TestNotNull(TEXT("Add Character creates a generated animation section"), GeneratorSection))
					{
						return true;
					}
					TestEqual(TEXT("The generated section retains the source character favorite"),
						GeneratorSection->GetSourceCharacterFavoriteId(), Options.CharacterFavoriteId);
					TestEqual(TEXT("The generated section retains the forward retargeter"),
						GeneratorSection->GetRetargeter().ToSoftObjectPath(), Options.ForwardRetargeterPath);
					TestEqual(TEXT("The generated section retains the reverse retargeter"),
						GeneratorSection->GetReverseRetargeter().ToSoftObjectPath(), Options.ReverseRetargeterPath);
					TestEqual(TEXT("The selected character resolves back to its source favorite"),
						FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), Options.CharacterFavoriteId);

					UMovieScene* MovieScene = State->Sequence->GetMovieScene();
					const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
					if (!MovieScene || !Sequencer.IsValid())
					{
						AddError(TEXT("The level sequence or its Sequencer went away during Add Character."));
						return true;
					}

					FString Error;
					if (!FAnimGenOfflineCharacterChecks::CheckMainActor(Creation, Options.SkeletalMeshPath, Error))
					{
						AddError(Error);
					}
					if (!FAnimGenOfflineCharacterChecks::CheckGeneratorSection(Creation, nullptr, Error))
					{
						AddError(Error);
					}
					if (!FAnimGenOfflineCharacterChecks::CheckTransformTrack(*MovieScene, Creation.MainActorBinding, FeatureCase.bAddTransformTrack, Error))
					{
						AddError(Error);
					}
					if (!FAnimGenOfflineCharacterChecks::CheckSpline(*MovieScene, Creation, FeatureCase.bCreateSpline, Error))
					{
						AddError(Error);
					}
					State->ClosedSequence = State->Sequence->GetLevelSequence();
					State->ClosedSequencer = Sequencer;
					State->ClosedCharacter = Creation.MainActor;
					State->ClosedSpline = Creation.SplineActor;
					State->MainActorBinding = Creation.MainActorBinding;
					State->bCanCheckRig = true;
					return true;
				}));

			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeReadinessPoll(
				[State, FeatureCase](int32 NumPolls)
				{
					return IsControlRigCheckReady(*State, FeatureCase.bSetupLayeredControlRig, NumPolls);
				}, 10.0)));
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, MeshCase, FeatureCase, CaseName]()
				{
					PushContext(CaseName);
					ON_SCOPE_EXIT
					{
						State->Sequence.Reset();
						PopContext();
					};
					if (State->bCanCheckRig)
					{
						const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
						FString Error;
						if (!Sequencer.IsValid())
						{
							AddError(TEXT("The Sequencer went away before the Control Rig check."));
						}
						else if (!FAnimGenOfflineCharacterChecks::CheckControlRig(*Sequencer, State->MainActorBinding,
							FeatureCase.bSetupLayeredControlRig, FSoftObjectPath(MeshCase.ControlRigPath), Error))
						{
							AddError(Error);
						}
					}
					if (State->Sequence.IsValid())
					{
						State->Sequence->Close();
					}
					++State->NumCompletedCases;
					return true;
				}));
			// Each case closes before the next one opens its own sequence.
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeReadinessPoll(&IsLevelSequenceClosed, 10.0)));
			if (IsUnattendedTestEditor())
			{
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeReadinessPoll(
					[State](int32)
					{
						if (State->ClosedSequencer.IsValid())
						{
							return false;
						}
						ReleaseTestMemory();
						return !State->ClosedSequencer.IsValid() && State->ClosedSequence.GetEvenIfUnreachable() == nullptr &&
							State->ClosedCharacter.GetEvenIfUnreachable() == nullptr &&
							State->ClosedSpline.GetEvenIfUnreachable() == nullptr;
					}, 10.0)));
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, CaseName]()
					{
						PushContext(CaseName);
						ON_SCOPE_EXIT
						{
							PopContext();
						};
						TestFalse(TEXT("The closed native Sequencer is destroyed"), State->ClosedSequencer.IsValid());
						TestNull(TEXT("The closed sequence is destroyed"), State->ClosedSequence.GetEvenIfUnreachable());
						TestNull(TEXT("The closed character is destroyed"), State->ClosedCharacter.GetEvenIfUnreachable());
						TestNull(TEXT("The closed spline is destroyed"), State->ClosedSpline.GetEvenIfUnreachable());
						return true;
					}));
			}
		}
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			constexpr int32 NumExpectedCases = 11;
			TestEqual(TEXT("Every character and feature combination completed"), State->NumCompletedCases, NumExpectedCases);
			AddInfo(FString::Printf(TEXT("Completed %d character setup combinations."), State->NumCompletedCases));
			return true;
		}));
	return true;
}

// 1. Create a character, publish valid frame data, and mark its generated section current.
// 2. Add a second character and verify that the first section still does not need regeneration.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAddCharacterPreservesGeneratedStateTest,
	"Animation.AnimGenOffline.Core.Sequencer.AddCharacterPreservesGeneratedState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAddCharacterPreservesGeneratedStateTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;

	const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence =
		MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_AddCharacterPreservesGeneratedState"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence->IsOpen()))
	{
		return false;
	}

	FAnimGenOfflineAddCharacterOptions Options;
	Options.SkeletalMeshPath =
		FSoftObjectPath(TestAssetPaths::UEFNMannequinMesh);
	Options.bCreateSpline = false;
	Options.bAddTransformTrack = false;
	Options.bSetupLayeredControlRig = false;

	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput FirstCreation;
	if (!TestTrue(TEXT("The first character is created"), FAnimGenOfflineMenuActions::AddCharacter(Options, FirstCreation)))
	{
		Sequence->Close();
		return false;
	}

	const TWeakObjectPtr<UAnimGenOfflineGeneratorSection> FirstSection = FirstCreation.GeneratorSection;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Sequence, FirstSection, Options]()
		{
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (Manager != nullptr && Manager->IsAutoGenerateSuppressed())
			{
				return false;
			}

			UAnimGenOfflineGeneratorSection* Section = FirstSection.Get();
			if (!TestNotNull(TEXT("The first character retains its generated section"), Section))
			{
				Sequence->Close();
				return true;
			}
			Section->SetNeedsRegenerate(false);

			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput SecondCreation;
			TestTrue(TEXT("The second character is created"), FAnimGenOfflineMenuActions::AddCharacter(Options, SecondCreation));
			TestFalse(TEXT("Adding a character preserves an up-to-date existing section"), Section->GetNeedsRegenerate());
			Sequence->Close();
			return true;
		}));
	return true;
}

// 1. Add Manny with a spline, transform track, and layered Control Rig.
// 2. Undo the creation and verify that the character folder and both spawnables disappear.
// 3. Wait another editor tick and confirm that deferred setup does not recreate them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAddCharacterUndoTest, "Animation.AnimGenOffline.Core.Sequencer.AddCharacterUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAddCharacterUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;

	const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_AddCharacterUndo"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence->IsOpen()))
	{
		return false;
	}

	FAnimGenOfflineAddCharacterOptions Options;
	Options.CharacterFavoriteId = FName("Tests.Favorite.Manny");
	Options.SkeletalMeshPath = FSoftObjectPath(TestAssetPaths::MannyMesh);
	Options.ControlRigAssetPath = FSoftObjectPath(TestAssetPaths::MannequinBodyControlRig);
	Options.bCreateSpline = true;
	Options.bAddTransformTrack = true;
	Options.bSetupLayeredControlRig = true;

	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
	if (!TestTrue(TEXT("Manny is created from its favorite"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
	{
		Sequence->Close();
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Sequence]()
		{
			TestTrue(TEXT("Undoing Add Character succeeds"), GEditor->UndoTransaction());
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			if (TestNotNull(TEXT("The level sequence retains its movie scene"), MovieScene))
			{
				TestEqual(TEXT("Undo removes the main and spline spawnables"), MovieScene->GetSpawnableCount(), 0);
				TestTrue(TEXT("Undo removes the character folder"), MovieScene->GetRootFolders().IsEmpty());
			}
			return true;
		}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Sequence]()
		{
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			if (TestNotNull(TEXT("The movie scene remains valid on the next tick"), MovieScene))
			{
				TestEqual(TEXT("The next tick does not restore spawnables"), MovieScene->GetSpawnableCount(), 0);
				TestTrue(TEXT("The next tick does not restore the character folder"), MovieScene->GetRootFolders().IsEmpty());
			}
			Sequence->Close();
			return true;
		}));
	return true;
}
// 1. Create Manny and UEFN characters with distinct favorite IDs, then select their actors, components, and splines.
// 2. Select Sequencer rows, folders, tracks, and sections and verify that their owning character resolves.
// 3. Verify that Sequencer selection takes precedence, conflicting IDs remain ambiguous, and only empty selection falls back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteSelectionTest,
	"Animation.AnimGenOffline.Core.Sequencer.CharacterFavoriteSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterFavoriteSelectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	struct FCharacterFavoriteSelectionState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Manny;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput UEFN;
		FGuid ComponentBinding;
	};
	const TSharedRef<FCharacterFavoriteSelectionState> State = MakeShared<FCharacterFavoriteSelectionState>();
	State->Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_CharacterFavoriteSelection"));
	if (!TestTrue(TEXT("The two-character test sequence is open"), State->Sequence->IsOpen()))
	{
		return false;
	}
	FAnimGenOfflineAddCharacterOptions Options;
	Options.CharacterFavoriteId = FName("Tests.Favorite.Manny");
	Options.SkeletalMeshPath = FSoftObjectPath(TestAssetPaths::MannyMesh);
	Options.bCreateSpline = true;
	Options.bAddTransformTrack = true;
	Options.bSetupLayeredControlRig = false;
	if (!TestTrue(TEXT("Manny is created from its favorite"), FAnimGenOfflineMenuActions::AddCharacter(Options, State->Manny)))
	{
		return false;
	}
	Options.CharacterFavoriteId = FName("Tests.Favorite.UEFN");
	Options.SkeletalMeshPath = FSoftObjectPath(TestAssetPaths::UEFNMannequinMesh);
	if (!TestTrue(TEXT("UEFN is created from its own favorite"), FAnimGenOfflineMenuActions::AddCharacter(Options, State->UEFN)))
	{
		return false;
	}
	UMovieScene* MovieScene = State->Sequence->GetMovieScene();
	const TSharedPtr<ISequencer> SetupSequencer = State->Sequence->GetSequencer();
	if (!TestNotNull(TEXT("The two-character movie scene"), MovieScene) ||
		!TestTrue(TEXT("The two-character Sequencer is available"), SetupSequencer.IsValid()))
	{
		return false;
	}
	State->ComponentBinding = MovieScene->AddPossessable(TEXT("FavoriteTestComponent"), USkeletalMeshComponent::StaticClass());
	FMovieScenePossessable* ComponentPossessable = MovieScene->FindPossessable(State->ComponentBinding);
	if (!TestNotNull(TEXT("The added component possessable"), ComponentPossessable))
	{
		return false;
	}
	ComponentPossessable->SetParent(State->UEFN.MainActorBinding, MovieScene);
	SetupSequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	// The outliner rows the selection assertions read come from the tree rebuild, so drive it here.
	SetupSequencer->RefreshTree();
	SetupSequencer->ForceEvaluate();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			ON_SCOPE_EXIT
			{
				GEditor->SelectNone(false, true, false);
				State->Sequence->Close();
			};
			if (!TestTrue(TEXT("The selection-test Sequencer remains available"), Sequencer.IsValid()) ||
				!TestTrue(TEXT("Both characters remain available"), State->Manny.MainActor.IsValid() && State->UEFN.MainActor.IsValid()))
			{
				return true;
			}
			const FName MannyFavorite("Tests.Favorite.Manny");
			const FName UEFNFavorite("Tests.Favorite.UEFN");
			const auto ClearSelection = [&Sequencer]()
				{
					Sequencer->EmptySelection();
					GEditor->SelectNone(false, true, false);
				};
			ClearSelection();
			GEditor->SelectActor(State->Manny.MainActor.Get(), true, false);
			TestEqual(TEXT("Selecting Manny resolves Manny"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), MannyFavorite);
			ClearSelection();
			GEditor->SelectActor(State->UEFN.MainActor.Get(), true, false);
			TestEqual(TEXT("Selecting UEFN resolves UEFN rather than Manny"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
			ClearSelection();
			GEditor->SelectActor(State->UEFN.SplineActor.Get(), true, false);
			TestEqual(TEXT("Selecting UEFN's spline resolves its attached character"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
			ClearSelection();
			GEditor->SelectComponent(State->UEFN.MainActor->FindComponentByClass<USkeletalMeshComponent>(), true, false);
			TestEqual(TEXT("Selecting UEFN's mesh component resolves its owner"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);

			ClearSelection();
			Sequencer->SelectObject(State->UEFN.MainActorBinding);
			GEditor->SelectNone(false, true, false);
			GEditor->SelectActor(State->Manny.MainActor.Get(), true, false);
			TestEqual(TEXT("A UEFN Sequencer selection takes priority over a stale Manny actor selection"),
				FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
			ClearSelection();
			Sequencer->SelectObject(State->ComponentBinding);
			TestEqual(TEXT("Component rows resolve their parent character binding"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
			ClearSelection();
			Sequencer->SelectObject(State->UEFN.SplineActorBinding);
			TestEqual(TEXT("Spline rows resolve the attached character"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
			ClearSelection();
			Sequencer->SelectFolder(State->UEFN.Folder.Get());
			TestEqual(TEXT("The UEFN character folder resolves UEFN"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);

			UMovieScene3DTransformTrack* TransformTrack = State->Sequence->GetMovieScene()->FindTrack<UMovieScene3DTransformTrack>(State->UEFN.MainActorBinding);
			if (TestNotNull(TEXT("UEFN has a transform track"), TransformTrack))
			{
				ClearSelection();
				Sequencer->SelectTrack(TransformTrack);
				TestEqual(TEXT("Selecting a character transform track resolves its favorite"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
				if (TestTrue(TEXT("The transform track has a section"), !TransformTrack->GetAllSections().IsEmpty()))
				{
					ClearSelection();
					Sequencer->SelectSection(TransformTrack->GetAllSections()[0]);
					TestEqual(TEXT("Selecting a transform section resolves its favorite"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), UEFNFavorite);
				}
			}
			ClearSelection();
			Sequencer->SelectObject(State->Manny.MainActorBinding);
			Sequencer->SelectObject(State->UEFN.MainActorBinding);
			TestTrue(TEXT("Conflicting selected character favorites are not guessed"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId().IsNone());
			ClearSelection();
			TestTrue(TEXT("An empty selection with multiple favorite IDs is ambiguous"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId().IsNone());
			UAnimGenOfflineGeneratorSection* UEFNSection = State->UEFN.GeneratorSection.Get();
			if (!TestNotNull(TEXT("UEFN keeps its generated animation section"), UEFNSection))
			{
				return true;
			}
			UEFNSection->SetSourceCharacterFavoriteId(NAME_None);
			Sequencer->SelectObject(State->UEFN.MainActorBinding);
			TestTrue(TEXT("Selecting a character without a favorite does not fall back to Manny"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId().IsNone());
			ClearSelection();
			TestEqual(TEXT("Only a genuinely empty selection uses the unambiguous sequence fallback"), FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId(), MannyFavorite);
			return true;
		}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeReadinessPoll(&IsLevelSequenceClosed, 10.0)));
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
