// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneComponent.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineCharacterPlaybackFixtures)

AAnimGenOfflineCharacterTestActor::AAnimGenOfflineCharacterTestActor()
{
	MainBody = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("MainBody"));
	SetRootComponent(MainBody);
}

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieSceneBinding.h"
#include "Modules/ModuleManager.h"
#include "ControlRig.h"
#include "ReferenceSkeleton.h"

#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "ControlRigObjectBinding.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineCharacterSource.h"
#include "Misc/ScopeExit.h"
#include "AnimGenOfflineComponentLocator.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "ControlRigAssetReference.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "Rigs/FKControlRig.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFrameData.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneSpawnRegister.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Blueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MovieSceneCommonHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "PreviewScene.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

// 1. Install playback compatibility on captured animation and vary actor, mesh, scale, and component offset.
// 2. Verify equivalent actors play, invalid configurations stop, and clearing the cache blocks movement.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterPlaybackIdentityTest,
	"Animation.AnimGenOffline.Core.Character.Playback.CompatibilityCondition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterPlaybackIdentityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FPreviewScene PreviewScene(FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false));
	UWorld* World = PreviewScene.GetWorld();
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh);
	if (!World || !Mesh)
	{
		AddError(TEXT("The playback fixture requires an editor world and the Manny mesh."));
		return false;
	}
	ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
	ASkeletalMeshActor* Replacement = World->SpawnActor<ASkeletalMeshActor>();
	if (!Actor || !Replacement)
	{
		AddError(TEXT("The playback fixture actors could not be spawned."));
		return false;
	}
	USkeletalMeshComponent* Component = Actor->GetSkeletalMeshComponent();
	USkeletalMeshComponent* ReplacementComponent = Replacement->GetSkeletalMeshComponent();
	if (!Component || !ReplacementComponent)
	{
		AddError(TEXT("The playback fixture requires skeletal mesh components."));
		return false;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Actor, "CharacterRoot");
	USceneComponent* ReplacementRoot = NewObject<USceneComponent>(Replacement, "CharacterRoot");
	if (!Root || !ReplacementRoot)
	{
		AddError(TEXT("The playback fixture requires independent actor roots."));
		return false;
	}
	Actor->SetRootComponent(Root);
	Replacement->SetRootComponent(ReplacementRoot);
	Root->RegisterComponent();
	ReplacementRoot->RegisterComponent();
	Component->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
	ReplacementComponent->AttachToComponent(ReplacementRoot, FAttachmentTransformRules::KeepRelativeTransform);
	Component->SetSkeletalMeshAsset(Mesh);
	ReplacementComponent->SetSkeletalMeshAsset(Mesh);
	FAnimGenOfflineComponentLocator Locator;
	if (!Locator.InitializeFromComponent(*Actor, *Component))
	{
		AddError(TEXT("The playback fixture requires a reproducible target."));
		return false;
	}
	FAnimGenOfflineCharacterContext Context;
	FText Error;
	if (!FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("Editor context exposes the runtime inspection result"), Context.MainMesh.Get() == Component);
	TStrongObjectPtr<UMovieScene> MovieScene(NewObject<UMovieScene>());
	const FGuid ActorBinding = MovieScene->AddPossessable(TEXT("Character"), AActor::StaticClass());
	UAnimGenOfflineGeneratorTrack* GeneratorTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(ActorBinding);
	if (!GeneratorTrack)
	{
		return false;
	}
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>(GeneratorTrack));
	GeneratorTrack->UMovieSceneTrack::AddSection(*Section);
	Section->ConfigureMainMesh(FGuid::NewGuid(), Locator, Context.ComponentToActor);
	Section->CreateAnimSequence();
	UAnimSequence* SavedAnimation = Section->GetAnimSequence();
	if (!SavedAnimation)
	{
		AddError(TEXT("The playback fixture requires stored animation."));
		return false;
	}
	TArray<FName> BoneNames;
	const FReferenceSkeleton& ReferenceSkeleton = Mesh->GetRefSkeleton();
	BoneNames.Reserve(ReferenceSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < ReferenceSkeleton.GetNum(); ++BoneIndex)
	{
		BoneNames.Add(ReferenceSkeleton.GetBoneName(BoneIndex));
	}
	FAnimGenOfflineFrameData ReferenceFrames(1, BoneNames, FFrameRate(30, 1));
	for (int32 BoneIndex = 0; BoneIndex < ReferenceSkeleton.GetNum(); ++BoneIndex)
	{
		ReferenceFrames.SetBoneTransform(0, BoneIndex, ReferenceSkeleton.GetRefBonePose()[BoneIndex]);
	}
	ReferenceFrames.ToAnimSequence(Mesh, *SavedAnimation);
	SavedAnimation->WaitOnExistingCompression();
	UAnimGenOfflineCharacterCondition::Install(*Section, *Section, Context.Identity + TEXT(":"));
	UAnimGenOfflineCharacterCondition* Condition = Cast<UAnimGenOfflineCharacterCondition>(Section->ConditionContainer.Condition);
	if (!Condition)
	{
		AddError(TEXT("The character playback condition was not installed."));
		return false;
	}
	TestTrue(TEXT("Generated data evaluates against the captured character"), Condition->MatchesActor(*Actor));
	TestTrue(TEXT("Equivalent respawns keep generated data usable"), Condition->MatchesActor(*Replacement));
	Actor->SetActorLocationAndRotation(FVector(123.0, -77.0, 9.0), FRotator(0.0, 37.0, 0.0));
	TestTrue(TEXT("Actor placement is independent of compatibility"), Condition->MatchesActor(*Actor));
	Actor->SetActorScale3D(FVector(2.0));
	TestFalse(TEXT("Changing scale suppresses stored motion"), Condition->MatchesActor(*Actor));
	Actor->SetActorScale3D(FVector::OneVector);
	TestTrue(TEXT("Restoring scale re-enables compatible data"), Condition->MatchesActor(*Actor));
	Component->SetSkeletalMeshAsset(nullptr);
	TestFalse(TEXT("Removing the selected mesh suppresses stored motion"), Condition->MatchesActor(*Actor));
	Component->SetSkeletalMeshAsset(Mesh);
	Component->SetRelativeLocation(FVector(10.0, 0.0, 0.0));
	TestFalse(TEXT("Configuration edits suppress stored motion"), Condition->MatchesActor(*Actor));
	TestTrue(TEXT("Compatibility failures preserve saved animation"), Section->GetAnimSequence() == SavedAnimation);
	Component->SetRelativeLocation(FVector::ZeroVector);
	TestTrue(TEXT("Restoring configuration restores compatibility"), Condition->MatchesActor(*Actor));
	Section->ClearAnimSequence();
	TestFalse(TEXT("Clearing body animation also suppresses its movement"), Condition->MatchesActor(*Actor));
	return true;
}

namespace UE::AnimGenOffline::Tests
{
	struct FCharacterPlaybackFixture
	{
		FPreviewScene PreviewScene{FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false)};
		FAnimGenOfflineTestLevelSequence Sequence{TEXT("LS_CharacterPlayback")};
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		TStrongObjectPtr<UBlueprint> Blueprint;
		int32 PelvisIndex = INDEX_NONE;
		FVector ReferencePelvis = FVector::ZeroVector;
		bool bRegisteredGenerator = false;

		~FCharacterPlaybackFixture()
		{
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const TWeakObjectPtr<UAnimGenOfflinePoseGenerator> Generator = Section ? Section->GetPoseGenerator() : nullptr;
			Sequence.Close();
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (Module && bRegisteredGenerator)
			{
				Module->GetRegistry().RemovePoseGeneratorEditorInstance(Generator.Get());
				Module->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
		}

		bool Initialize(FAutomationTestBase& Test, bool bPublishAnimation = true)
		{
			FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry().RegisterPoseGenerator(
				UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			bRegisteredGenerator = true;
			UWorld* PreviewWorld = PreviewScene.GetWorld();
			const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
			UMovieScene* MovieScene = Sequence.GetMovieScene();
			USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
			if (!PreviewWorld || !Sequencer || !MovieScene || !Mesh)
			{
				Test.AddError(TEXT("Playback requires the sequence, preview world, and Manny mesh."));
				return false;
			}
			Blueprint.Reset(CreateDefaultMeshBlueprint(*Mesh, "Secondary", "MainBody"));
			UBlueprint* CharacterBlueprint = Blueprint.Get();
			USimpleConstructionScript* ConstructionScript = CharacterBlueprint ? CharacterBlueprint->SimpleConstructionScript.Get() : nullptr;
			if (!CharacterBlueprint || !ConstructionScript)
			{
				return false;
			}
			for (USCS_Node* Node : ConstructionScript->GetAllNodes())
			{
				USkeletalMeshComponent* MeshTemplate = Node ? Cast<USkeletalMeshComponent>(Node->ComponentTemplate.Get()) : nullptr;
				if (Node && Node->GetVariableName() == "MainBody" && MeshTemplate)
				{
					MeshTemplate->SetRelativeTransform(FTransform(FRotator(0.0, 30.0, 0.0), FVector(40.0, 0.0, 70.0)));
					MeshTemplate->SetVisibility(false);
					MeshTemplate->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
					MeshTemplate->SetDisablePostProcessBlueprint(true);
				}
			}
			FKismetEditorUtilities::CompileBlueprint(CharacterBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
			UClass* ActorClass = CharacterBlueprint->GeneratedClass.Get();
			if (!ActorClass)
			{
				return false;
			}
			FText SpawnError;
			AActor* SourceActor = SpawnCharacterBlueprintDefaults(*PreviewWorld, *ActorClass, SpawnError);
			FAnimGenOfflineComponentLocator Locator;
			Locator.ComponentPath.Add("MainBody");
			USkeletalMeshComponent* Main = SourceActor ? Locator.ResolveComponent(*SourceActor) : nullptr;
			if (!SourceActor || !Main)
			{
				Test.AddError(TEXT("The playback Blueprint must construct both skeletal meshes."));
				return false;
			}
			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
			Input.PreparedActor = SourceActor;
			Input.bCreateSpline = false;
			Input.bAddTransformTrack = false;
			Input.bSetupLayeredControlRig = false;
			Input.bCreateDefaultPoseGenerator = false;
			Input.PoseGenerator = NewObject<UAnimGenOfflineRegressionGenerator>();
			if (!Input.MainMesh.InitializeFromComponent(*SourceActor, *Main))
			{
				Test.AddError(TEXT("The playback fixture requires a reproducible Main Mesh locator."));
				return false;
			}
			FAnimGenOfflineCharacterSettings Settings;
			Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
			Settings.ActorClassPath = FSoftClassPath(SourceActor->GetClass());
			Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
			Settings.MainMesh = Input.MainMesh;
			Settings.bCreateSpline = false;
			Settings.bAddTransformTrack = false;
			Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
			Input.CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(Settings);
			if (!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Creation))
			{
				Test.AddError(Input.Error.ToString());
				return false;
			}
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
			if (!Section || !LevelSequence ||
				!MovieSceneHelpers::GetObjectTemplate(LevelSequence, Creation.MainActorBinding, Sequencer->GetSharedPlaybackState()))
			{
				Test.AddError(TEXT("Playback requires an explicit sequence-owned character."));
				return false;
			}
			UMovieSceneSpawnTrack* SpawnTrack = MovieScene->FindTrack<UMovieSceneSpawnTrack>(Creation.MainActorBinding);
			UMovieSceneBoolSection* SpawnSection = SpawnTrack && SpawnTrack->GetAllSections().Num() == 1
				? Cast<UMovieSceneBoolSection>(SpawnTrack->GetAllSections()[0]) : nullptr;
			if (!SpawnSection || !Test.TestTrue(TEXT("Prepared characters have an all-range spawn section"), SpawnSection->GetRange() == TRange<FFrameNumber>::All()))
			{
				Test.AddError(TEXT("Prepared character creation requires a valid spawn section."));
				return false;
			}
			bool bSpawned = false;
			if (!SpawnSection->GetChannel().Evaluate(FFrameTime(0), bSpawned) || !bSpawned)
			{
				Test.AddError(TEXT("Prepared character spawn defaults must evaluate to true."));
				return false;
			}
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				for (const UMovieSceneTrack* Track : Binding.GetTracks())
				{
					if (Track && Track->IsA<UMovieSceneControlRigParameterTrack>())
					{
						Test.AddError(TEXT("Prepared creation must not automatically add rigs for the main or secondary meshes."));
						return false;
					}
				}
			}
			MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
			Section->SetRange(TRange<FFrameNumber>(0, 2400));
			FAnimGenOfflineCharacterContext Context;
			FText Error;
			if (!FAnimGenOfflineCharacterContext::Resolve(*Section, *Sequencer, Context, Error))
			{
				Test.AddError(Error.ToString());
				return false;
			}
			const FReferenceSkeleton& Reference = Mesh->GetRefSkeleton();
			PelvisIndex = Reference.FindBoneIndex(TEXT("pelvis"));
			if (PelvisIndex == INDEX_NONE)
			{
				Test.AddError(TEXT("The playback mesh requires a pelvis bone."));
				return false;
			}
			ReferencePelvis = Reference.GetRefBonePose()[PelvisIndex].GetTranslation();
			TArray<FName> BoneNames;
			BoneNames.Reserve(Reference.GetNum());
			for (int32 BoneIndex = 0; BoneIndex < Reference.GetNum(); ++BoneIndex)
			{
				BoneNames.Add(Reference.GetBoneName(BoneIndex));
			}
			FAnimGenOfflineFrameData Data(3, BoneNames, FFrameRate(30, 1));
			TArray<FTransform> Trajectory;
			Trajectory.Reserve(3);
			for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
			{
				for (int32 BoneIndex = 0; BoneIndex < Reference.GetNum(); ++BoneIndex)
				{
					FTransform BoneTransform = Reference.GetRefBonePose()[BoneIndex];
					if (BoneIndex == PelvisIndex)
					{
						BoneTransform.AddToTranslation(FVector(0.0, 0.0, 20.0 * (FrameIndex + 1)));
					}
					Data.SetBoneTransform(FrameIndex, BoneIndex, BoneTransform);
				}
				Trajectory.Add(Context.ComponentToActor * FTransform(FVector(100.0 * (FrameIndex + 1), 0.0, 0.0)));
			}
			Data.SetTrajectoryTransforms(Trajectory);
			Data.SetTrajectoryDrivesActor(true);
			if (!FAnimGenOfflineCharacterContext::GetIdentity(*Section, *Sequencer, Data.CharacterIdentity, Error))
			{
				Test.AddError(Error.ToString());
				return false;
			}
			Section->SetFrameData(MoveTemp(Data));
			TArray<FTransform> ActorTransforms;
			if (!FAnimGenOfflineEditorHelpers::BuildCharacterActorTransforms(*Section, *Sequencer, Section->GetFrameData(), ActorTransforms, Error))
			{
				Test.AddError(FString::Printf(TEXT("The playback fixture could not sample actor movement: %s"), *Error.ToString()));
				return false;
			}
			if (!EnsureActorTransformSources(*Section, *Sequencer))
			{
				Test.AddError(TEXT("The playback fixture could not prepare actor transform sources."));
				return false;
			}
			if (!FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer))
			{
				Test.AddError(TEXT("The playback fixture could not publish actor movement."));
				return false;
			}
			if (!bPublishAnimation)
			{
				return true;
			}
			UAnimSequence* Animation = NewObject<UAnimSequence>(Section);
			Section->GetFrameData().ToAnimSequence(Mesh, *Animation);
			Animation->WaitOnExistingCompression();
			Section->SetAnimSequence(*Animation);
			return true;
		}

		AActor* ResolveActor() const
		{
			const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
			if (!Sequencer)
			{
				return nullptr;
			}
			for (const TWeakObjectPtr<UObject>& Object : Sequencer->FindBoundObjects(Creation.MainActorBinding, Sequencer->GetFocusedTemplateID()))
			{
				if (AActor* Actor = Cast<AActor>(Object.Get()))
				{
					return Actor;
				}
			}
			return nullptr;
		}

		bool Evaluate(FAutomationTestBase& Test, FFrameNumber Tick, FVector& OutActorPosition, FVector& OutPelvisPosition)
		{
			const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			if (!Sequencer || !Section)
			{
				return false;
			}
			Sequencer->SetLocalTimeDirectly(Tick, false);
			Sequencer->ForceEvaluate();
			AActor* Actor = ResolveActor();
			USkeletalMeshComponent* Main = Actor ? Section->GetMainMeshLocator().ResolveComponent(*Actor) : nullptr;
			if (!Actor || !Main)
			{
				Test.AddError(TEXT("The character and Main Mesh must exist after evaluation."));
				return false;
			}
			Main->TickAnimation(0.0f, false);
			Main->RefreshBoneTransforms();
			const TArrayView<const FTransform> BonePose = Main->GetBoneSpaceTransformsView();
			if (!BonePose.IsValidIndex(PelvisIndex))
			{
				Test.AddError(TEXT("Playback did not produce the Main Mesh bone pose."));
				return false;
			}
			OutActorPosition = Actor->GetActorLocation();
			OutPelvisPosition = BonePose[PelvisIndex].GetTranslation();
			return true;
		}
	};
}

// 1. Evaluate generated body and actor motion, respawn the character, then change and restore scale.
// 2. Verify first frame playback, fixed offset movement, compatibility gating, and preserved animation.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterPlaybackEvaluationTest,
	"Animation.AnimGenOffline.Core.Character.Playback.FirstEvaluationAndRespawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterPlaybackEvaluationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	Tests::FCharacterPlaybackFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	if (!Sequencer || !Section)
	{
		return false;
	}
	UAnimSequence* SavedAnimation = Section->GetAnimSequence();
	FVector ActorPosition;
	FVector PelvisPosition;
	if (!Fixture.Evaluate(*this, FFrameNumber(0), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestTrue(TEXT("First evaluation applies the selected body animation"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 20.0), 0.1));
	TestTrue(TEXT("First evaluation applies actor movement once through the fixed mesh offset"),
		ActorPosition.Equals(FVector(100.0, 0.0, 0.0), 0.1));
	const TWeakObjectPtr<AActor> PreviousActor = Fixture.ResolveActor();
	if (!Sequencer->GetSpawnRegister().DestroySpawnedObject(Fixture.Creation.MainActorBinding,
		Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), 0))
	{
		AddError(TEXT("The fixture could not release its spawnable for the respawn check."));
		return false;
	}
	Sequencer->InvalidateCachedData();
	if (!Fixture.Evaluate(*this, FFrameNumber(800), ActorPosition, PelvisPosition))
	{
		return false;
	}
	AActor* Replacement = Fixture.ResolveActor();
	if (!Replacement)
	{
		return false;
	}
	TestTrue(TEXT("Evaluation creates an equivalent replacement actor"), PreviousActor.Get() != Replacement);
	TestTrue(TEXT("The replacement evaluates body animation on its first frame"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 40.0), 0.1));
	TestTrue(TEXT("The replacement evaluates generated movement on its first frame"),
		ActorPosition.Equals(FVector(200.0, 0.0, 0.0), 0.1));
	Replacement->SetActorScale3D(FVector(2.0));
	if (!Fixture.Evaluate(*this, FFrameNumber(1600), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestFalse(TEXT("An incompatible scale stops the next generated body sample"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 60.0), 0.1));
	TestFalse(TEXT("An incompatible scale stops the next generated movement sample"),
		ActorPosition.Equals(FVector(300.0, 0.0, 0.0), 0.1));
	Replacement = Fixture.ResolveActor();
	if (!Replacement)
	{
		return false;
	}
	Replacement->SetActorScale3D(FVector::OneVector);
	if (!Fixture.Evaluate(*this, FFrameNumber(0), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestTrue(TEXT("Restoring compatible scale resumes body animation"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 20.0), 0.1));
	TestTrue(TEXT("Restoring compatible scale resumes actor movement"),
		ActorPosition.Equals(FVector(100.0, 0.0, 0.0), 0.1));
	TestTrue(TEXT("Target invalidation preserves the saved animation"), Section->GetAnimSequence() == SavedAnimation);
	return true;
}

// 1. Publish fresh motion beside a stale sibling, attempt incompatible publication, then regenerate the sibling.
// 2. Verify old caches remain guarded, published sections survive failure, and fresh body and movement play.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterSiblingPublicationTest,
	"Animation.AnimGenOffline.Core.Character.Playback.RegenerateWithStaleSibling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterSiblingPublicationTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("EnsureDependenciesAreLoaded: \\[ConditionalPostLoad Dependency\\] .*LS_CharacterPlayback[^\\r\\n]*\\.AnimSequence_[0-9]+\\.AssetImportData"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	using namespace UE::AnimGenOffline;
	Tests::FCharacterPlaybackFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	UAnimGenOfflineGeneratorSection* First = Fixture.Creation.GeneratorSection.Get();
	UAnimGenOfflineGeneratorTrack* Track = First ? First->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() : nullptr;
	UAnimSequence* FirstAnimation = First ? First->GetAnimSequence() : nullptr;
	if (!Sequencer || !First || !Track || !FirstAnimation)
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Second = DuplicateObject<UAnimGenOfflineGeneratorSection>(First, Track);
	if (!Second)
	{
		return false;
	}
	Second->SetRange(TRange<FFrameNumber>(2400, 4800));
	Track->UMovieSceneTrack::AddSection(*Second);
	AActor* InitialActor = Fixture.ResolveActor();
	USkeletalMeshComponent* Main = InitialActor ? Second->GetMainMeshLocator().ResolveComponent(*InitialActor) : nullptr;
	USkeletalMesh* Mesh = Main ? Main->GetSkeletalMeshAsset() : nullptr;
	UAnimSequence* SecondAnimation = NewObject<UAnimSequence>(Second);
	if (!Mesh || !SecondAnimation)
	{
		AddError(TEXT("Sibling publication requires the selected mesh and an initialized animation."));
		return false;
	}
	Second->GetFrameData().ToAnimSequence(Mesh, *SecondAnimation);
	SecondAnimation->WaitOnExistingCompression();
	Second->SetAnimSequence(*SecondAnimation, Second->GetFrameData().CharacterIdentity);
	if (!FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Second, *Sequencer))
	{
		AddError(TEXT("Both sibling sections must begin with compatible generated body and movement data."));
		return false;
	}
	const FString PreviousIdentity = Second->GetFrameData().CharacterIdentity;
	USkeletalMesh* AlternateMesh = LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::QuinnMesh);
	if (!Main || !AlternateMesh)
	{
		return false;
	}
	Main->SetSkeletalMeshAsset(AlternateMesh);
	First->MarkAsChanged();
	Second->MarkAsChanged();
	const auto CreatePublishedAnimation = [](UAnimGenOfflineGeneratorSection& Owner, USkeletalMesh& TargetMesh,
		const FAnimGenOfflineFrameData& Data) -> UAnimSequence*
	{
		UAnimSequence* Animation = NewObject<UAnimSequence>(&Owner);
		if (!Animation)
		{
			return nullptr;
		}
		Data.ToAnimSequence(&TargetMesh, *Animation);
		Animation->WaitOnExistingCompression();
		Animation->SetRetargetSourceAsset(&TargetMesh);
		Animation->UpdateRetargetSourceAssetData();
		return Animation;
	};
	FAnimGenOfflineFrameData FreshData = First->GetFrameData();
	FText Error;
	if (!FAnimGenOfflineCharacterContext::GetIdentity(*First, *Sequencer, FreshData.CharacterIdentity, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	if (!TestTrue(TEXT("Fresh publication omits incompatible sibling movement"),
		FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*First, *Sequencer, &FreshData)))
	{
		return false;
	}
	if (!TestNotEqual(TEXT("Changing the selected mesh changes the publication identity"), FreshData.CharacterIdentity, PreviousIdentity))
	{
		return false;
	}
	UAnimSequence* FreshAnimation = CreatePublishedAnimation(*First, *AlternateMesh, FreshData);
	if (!FreshAnimation)
	{
		return false;
	}
	First->SetFrameData(FreshData);
	First->SetAnimSequence(*FreshAnimation, FreshData.CharacterIdentity);
	TestEqual(TEXT("Omitted sibling retains its old frame identity"), Second->GetFrameData().CharacterIdentity, PreviousIdentity);
	TestTrue(TEXT("Omitted sibling retains its saved animation"), Second->GetAnimSequence() == SecondAnimation);
	TestEqual(TEXT("Omitted sibling retains its cached animation identity"), Second->GetAnimSequenceCharacterIdentity(), PreviousIdentity);
	AActor* Actor = Fixture.ResolveActor();
	const UAnimGenOfflineCharacterCondition* SecondCondition = Cast<UAnimGenOfflineCharacterCondition>(Second->ConditionContainer.Condition);
	if (!Actor || !SecondCondition)
	{
		return false;
	}
	TestFalse(TEXT("The retained sibling body remains guarded"), SecondCondition->MatchesActor(*Actor));
	FVector ActorPosition;
	FVector PelvisPosition;
	if (!Fixture.Evaluate(*this, FFrameNumber(0), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestEqual(TEXT("The fresh first section evaluates body motion"),
		PelvisPosition, Fixture.ReferencePelvis + FVector(0.0, 0.0, 20.0), 0.1f);
	TestTrue(TEXT("The fresh first section evaluates actor movement"), ActorPosition.Equals(FVector(100.0, 0.0, 0.0), 0.1));
	if (!Fixture.Evaluate(*this, FFrameNumber(3200), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestFalse(TEXT("The stale sibling body does not evaluate"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 40.0), 0.1));
	TestFalse(TEXT("The stale sibling movement does not evaluate"), ActorPosition.Equals(FVector(200.0, 0.0, 0.0), 0.1));
	UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(First->GetMovieScene(), First->GetBindingGuid());
	UMovieScene3DTransformTrack* Movement = Sources ? Sources->GeneratedTransformTrack.Get() : nullptr;
	if (!Movement)
	{
		return false;
	}
	const TArray<UMovieSceneSection*> PublishedSections(Movement->GetAllSections());
	FAnimGenOfflineFrameData IncompatibleData = FreshData;
	IncompatibleData.CharacterIdentity = PreviousIdentity;
	TestFalse(TEXT("The currently publishing section still rejects incompatible data"),
		RebuildGeneratedActorTransforms(*First, &IncompatibleData, false, Sequencer.Get()));
	TestTrue(TEXT("Rejected current publication preserves generated sections"), Movement->GetAllSections() == PublishedSections);
	FAnimGenOfflineFrameData SecondData = Second->GetFrameData();
	SecondData.CharacterIdentity = FreshData.CharacterIdentity;
	if (!TestTrue(TEXT("The second section can regenerate while keeping the fresh first section"),
		FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Second, *Sequencer, &SecondData)))
	{
		return false;
	}
	UAnimSequence* RegeneratedAnimation = CreatePublishedAnimation(*Second, *AlternateMesh, SecondData);
	if (!RegeneratedAnimation)
	{
		return false;
	}
	Second->SetFrameData(SecondData);
	Second->SetAnimSequence(*RegeneratedAnimation, SecondData.CharacterIdentity);
	if (!Fixture.Evaluate(*this, FFrameNumber(3200), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestEqual(TEXT("Regenerated sibling evaluates body motion"),
		PelvisPosition, Fixture.ReferencePelvis + FVector(0.0, 0.0, 40.0), 0.1f);
	TestTrue(TEXT("Regenerated sibling evaluates actor movement"), ActorPosition.Equals(FVector(200.0, 0.0, 0.0), 0.1));
	return true;
}

// 1. Publish movement with a malformed compatible sibling across existing authoring track configurations.
// 2. Verify failure restores exact tracks, sections, flags, keys, suppression state, time, and dirtiness.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterMovementRollbackTest,
	"Animation.AnimGenOffline.Core.Character.Playback.MovementPublicationRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterMovementRollbackTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	struct FChannelSnapshot
	{
		TOptional<double> Default;
		TArray<FFrameNumber> Times;
		TArray<FMovieSceneDoubleValue> Values;
	};
	struct FSectionSnapshot
	{
		UMovieSceneSection* Section = nullptr;
		TRange<FFrameNumber> Range;
		int32 Row = 0;
		bool bActive = false;
		UObject* Condition = nullptr;
		EShow3DTrajectory Visibility = EShow3DTrajectory::EST_Never;
		TArray<FChannelSnapshot> Channels;
	};
	struct FTrackSnapshot
	{
		UMovieSceneTrack* Track = nullptr;
		bool bEvalDisabled = false;
		bool bLocalEvalDisabled = false;
		TArray<UMovieSceneSection*> Sections;
		TArray<FSectionSnapshot> SectionStates;
	};
	const TCHAR* CaseNames[] = {TEXT("Missing authoring"), TEXT("Empty authoring"), TEXT("Keyed authoring")};
	for (int32 CaseIndex = 0; CaseIndex < UE_ARRAY_COUNT(CaseNames); ++CaseIndex)
	{
		const FString CaseName(CaseNames[CaseIndex]);
		AddInfo(CaseName);
		Tests::FCharacterPlaybackFixture Fixture;
		if (!Fixture.Initialize(*this, false))
		{
			return false;
		}
		const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
		UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
		UAnimGenOfflineGeneratorTrack* Sources = Section ? Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() : nullptr;
		UMovieScene* MovieScene = Fixture.Sequence.GetMovieScene();
		UMovieScene3DTransformTrack* PreviousAuthoring = Sources ? Sources->AuthoringTransformTrack.Get() : nullptr;
		UMovieScene3DTransformTrack* PreviousGenerated = Sources ? Sources->GeneratedTransformTrack.Get() : nullptr;
		if (!Sequencer || !Section || !Sources || !MovieScene || !PreviousAuthoring || !PreviousGenerated)
		{
			AddError(TEXT("Movement rollback requires the initialized character and movement tracks."));
			return false;
		}
		UMovieScene3DTransformSection* OldSuppressedSection = PreviousAuthoring->GetAllSections().IsEmpty()
			? nullptr : Cast<UMovieScene3DTransformSection>(PreviousAuthoring->GetAllSections()[0]);
		if (!OldSuppressedSection)
		{
			AddError(TEXT("Movement rollback requires an existing authoring section for stale visibility state."));
			return false;
		}
		MovieScene->RemoveTrack(*PreviousGenerated);
		MovieScene->RemoveTrack(*PreviousAuthoring);
		Sources->SuppressedTrajectorySettings.Reset();
		Sources->bAuthoringTransformEvalDisabled = CaseIndex != 1;
		UMovieScene3DTransformTrack* ExistingAuthoring = nullptr;
		if (CaseIndex > 0)
		{
			ExistingAuthoring = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Section->GetBindingGuid());
			if (!ExistingAuthoring)
			{
				return false;
			}
			ExistingAuthoring->SetPropertyNameAndPath(TEXT("Transform"), TEXT("Transform"));
			ExistingAuthoring->SetEvalDisabled(CaseIndex == 1);
			ExistingAuthoring->SetLocalEvalDisabled(CaseIndex == 2);
		}
		if (CaseIndex == 2)
		{
			if (!ExistingAuthoring)
			{
				return false;
			}
			for (int32 SectionIndex = 0; SectionIndex < 2; ++SectionIndex)
			{
				UMovieScene3DTransformSection* AuthoringSection = Cast<UMovieScene3DTransformSection>(ExistingAuthoring->CreateNewSection());
				if (!AuthoringSection)
				{
					return false;
				}
				AuthoringSection->SetRange(TRange<FFrameNumber>(SectionIndex * 4000, (SectionIndex + 1) * 4000));
				AuthoringSection->SetRowIndex(SectionIndex);
				AuthoringSection->SetIsActive(SectionIndex == 0);
				AuthoringSection->SetShow3DTrajectory(SectionIndex == 0
					? EShow3DTrajectory::EST_Always : EShow3DTrajectory::EST_OnlyWhenSelected);
				const TArrayView<FMovieSceneDoubleChannel*> Channels = AuthoringSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (Channels.Num() != 9)
				{
					return false;
				}
				for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
				{
					FMovieSceneDoubleChannel* Channel = Channels[ChannelIndex];
					if (!Channel)
					{
						return false;
					}
					const double Default = ChannelIndex < 6 ? 10.0 * SectionIndex + ChannelIndex : 1.0;
					Channel->SetDefault(Default);
					Channel->AddLinearKey(FFrameNumber(SectionIndex * 4000), Default);
					Channel->AddCubicKey(FFrameNumber(SectionIndex * 4000 + 1600), ChannelIndex < 6 ? Default + 2.0 : 1.0);
				}
				ExistingAuthoring->UMovieSceneTrack::AddSection(*AuthoringSection);
			}
			OldSuppressedSection->SetShow3DTrajectory(EShow3DTrajectory::EST_Never);
			Sources->SuppressedTrajectorySettings.Add(OldSuppressedSection, EShow3DTrajectory::EST_Always);
		}
		UAnimGenOfflineGeneratorSection* Sibling = DuplicateObject<UAnimGenOfflineGeneratorSection>(Section, Sources);
		if (!Sibling)
		{
			return false;
		}
		Sibling->SetRange(TRange<FFrameNumber>(2400, 4000));
		Sources->UMovieSceneTrack::AddSection(*Sibling);
		Sources->GeneratedTrajectorySectionOrder.Insert(Sibling, 0);
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
		TArray<FTransform> ActorTransforms;
		FText Error;
		if (!FAnimGenOfflineEditorHelpers::BuildCharacterActorTransforms(*Section, *Sequencer,
			Section->GetFrameData(), ActorTransforms, Error))
		{
			AddError(FString::Printf(TEXT("%s: the current section must pass preflight before sibling failure: %s"), *CaseName, *Error.ToString()));
			return false;
		}
		if (!FAnimGenOfflineCharacterContext::MatchesIdentity(*Sibling, *Sequencer, Sibling->GetFrameData().CharacterIdentity))
		{
			AddError(TEXT("The malformed sibling must remain compatible so rebuilding cannot skip it."));
			return false;
		}
		TArray<FTransform> SiblingTransforms;
		if (!TestFalse(CaseName + TEXT(": sibling range deliberately disagrees with its frame count"),
			FAnimGenOfflineEditorHelpers::BuildCharacterActorTransforms(*Sibling, *Sequencer,
				Sibling->GetFrameData(), SiblingTransforms, Error)))
		{
			return false;
		}
		if (CaseIndex == 2 && !TestTrue(TEXT("The keyed rollback case retains its stale suppression entry before publication"),
			Sources->SuppressedTrajectorySettings.Contains(OldSuppressedSection)
				&& OldSuppressedSection->GetShow3DTrajectory() == EShow3DTrajectory::EST_Never))
		{
			return false;
		}
		const FMovieSceneBinding* Binding = MovieScene->FindBinding(Section->GetBindingGuid());
		if (!Binding)
		{
			return false;
		}
		const TArray<UMovieSceneTrack*> PreviousTracks = Binding->GetTracks();
		const TArray<TObjectPtr<UMovieSceneSection>> PreviousOrder = Sources->GeneratedTrajectorySectionOrder;
		const TMap<TObjectPtr<UMovieScene3DTransformSection>, EShow3DTrajectory> PreviousSuppressed = Sources->SuppressedTrajectorySettings;
		const bool bPreviousAuthoringSetting = Sources->bAuthoringTransformEvalDisabled;
		const FFrameTime PreviousTime = Sequencer->GetLocalTime().Time;
		const bool bPreviousDirty = CaseIndex == 1;
		MovieScene->GetPackage()->SetDirtyFlag(bPreviousDirty);
		TArray<UMovieSceneTrack*> TracksToInspect = PreviousTracks;
		TracksToInspect.Add(PreviousAuthoring);
		TracksToInspect.Add(PreviousGenerated);
		TArray<FTrackSnapshot> Snapshots;
		Snapshots.Reserve(TracksToInspect.Num());
		for (UMovieSceneTrack* Track : TracksToInspect)
		{
			if (!Track)
			{
				return false;
			}
			FTrackSnapshot& TrackSnapshot = Snapshots.AddDefaulted_GetRef();
			TrackSnapshot.Track = Track;
			TrackSnapshot.bEvalDisabled = Track->IsEvalDisabled(false);
			TrackSnapshot.bLocalEvalDisabled = Track->IsLocalEvalDisabled();
			TrackSnapshot.Sections = Track->GetAllSections();
			TrackSnapshot.SectionStates.Reserve(TrackSnapshot.Sections.Num());
			for (UMovieSceneSection* TrackSection : TrackSnapshot.Sections)
			{
				if (!TrackSection)
				{
					return false;
				}
				FSectionSnapshot& SectionSnapshot = TrackSnapshot.SectionStates.AddDefaulted_GetRef();
				SectionSnapshot.Section = TrackSection;
				SectionSnapshot.Range = TrackSection->GetRange();
				SectionSnapshot.Row = TrackSection->GetRowIndex();
				SectionSnapshot.bActive = TrackSection->IsActive();
				SectionSnapshot.Condition = TrackSection->ConditionContainer.Condition.Get();
				UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TrackSection);
				if (!TransformSection)
				{
					continue;
				}
				SectionSnapshot.Visibility = TransformSection->GetShow3DTrajectory();
				const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				SectionSnapshot.Channels.Reserve(Channels.Num());
				for (const FMovieSceneDoubleChannel* Channel : Channels)
				{
					if (!Channel)
					{
						return false;
					}
					FChannelSnapshot& ChannelSnapshot = SectionSnapshot.Channels.AddDefaulted_GetRef();
					ChannelSnapshot.Default = Channel->GetDefault();
					const auto ChannelData = Channel->GetData();
					ChannelSnapshot.Times.Append(ChannelData.GetTimes().GetData(), ChannelData.GetTimes().Num());
					ChannelSnapshot.Values.Append(ChannelData.GetValues().GetData(), ChannelData.GetValues().Num());
				}
			}
		}
		TestFalse(CaseName + TEXT(": malformed sibling prevents publication after valid current preflight"),
			FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer));
		Binding = MovieScene->FindBinding(Section->GetBindingGuid());
		if (!Binding)
		{
			return false;
		}
		TestTrue(CaseName + TEXT(": exact binding track pointers and order survive"), Binding->GetTracks() == PreviousTracks);
		TestTrue(CaseName + TEXT(": stale authoring association survives"), Sources->AuthoringTransformTrack == PreviousAuthoring);
		TestTrue(CaseName + TEXT(": stale generated association survives"), Sources->GeneratedTransformTrack == PreviousGenerated);
		TestEqual(CaseName + TEXT(": stored authoring evaluation choice survives"), Sources->bAuthoringTransformEvalDisabled, bPreviousAuthoringSetting);
		TestTrue(CaseName + TEXT(": publication order survives"), Sources->GeneratedTrajectorySectionOrder == PreviousOrder);
		TestEqual(CaseName + TEXT(": suppression entry count survives"), Sources->SuppressedTrajectorySettings.Num(), PreviousSuppressed.Num());
		for (const TPair<TObjectPtr<UMovieScene3DTransformSection>, EShow3DTrajectory>& Setting : PreviousSuppressed)
		{
			const EShow3DTrajectory* Visibility = Sources->SuppressedTrajectorySettings.Find(Setting.Key);
			TestTrue(CaseName + TEXT(": original suppression entry survives"), Visibility && *Visibility == Setting.Value);
		}
		TestTrue(CaseName + TEXT(": evaluation time survives"), Sequencer->GetLocalTime().Time == PreviousTime);
		TestEqual(CaseName + TEXT(": original package dirty state survives"), MovieScene->GetPackage()->IsDirty(), bPreviousDirty);
		for (const FTrackSnapshot& TrackSnapshot : Snapshots)
		{
			UMovieSceneTrack* Track = TrackSnapshot.Track;
			if (!Track)
			{
				return false;
			}
			const FString TrackLabel = CaseName + TEXT("/") + Track->GetName();
			TestEqual(TrackLabel + TEXT(": serialized evaluation flag"), Track->IsEvalDisabled(false), TrackSnapshot.bEvalDisabled);
			TestEqual(TrackLabel + TEXT(": local evaluation flag"), Track->IsLocalEvalDisabled(), TrackSnapshot.bLocalEvalDisabled);
			TestTrue(TrackLabel + TEXT(": section pointers and order"), Track->GetAllSections() == TrackSnapshot.Sections);
			for (const FSectionSnapshot& SectionSnapshot : TrackSnapshot.SectionStates)
			{
				UMovieSceneSection* TrackSection = SectionSnapshot.Section;
				if (!TrackSection)
				{
					return false;
				}
				const FString SectionLabel = TrackLabel + TEXT("/") + TrackSection->GetName();
				TestTrue(SectionLabel + TEXT(": range"), TrackSection->GetRange() == SectionSnapshot.Range);
				TestEqual(SectionLabel + TEXT(": row"), TrackSection->GetRowIndex(), SectionSnapshot.Row);
				TestEqual(SectionLabel + TEXT(": active flag"), TrackSection->IsActive(), SectionSnapshot.bActive);
				TestTrue(SectionLabel + TEXT(": condition"), TrackSection->ConditionContainer.Condition.Get() == SectionSnapshot.Condition);
				UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TrackSection);
				if (!TransformSection)
				{
					continue;
				}
				TestTrue(SectionLabel + TEXT(": trajectory visibility"), TransformSection->GetShow3DTrajectory() == SectionSnapshot.Visibility);
				const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (!TestEqual(SectionLabel + TEXT(": channel count"), Channels.Num(), SectionSnapshot.Channels.Num()))
				{
					return false;
				}
				for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
				{
					const FMovieSceneDoubleChannel* Channel = Channels[ChannelIndex];
					if (!Channel)
					{
						return false;
					}
					const FChannelSnapshot& ChannelSnapshot = SectionSnapshot.Channels[ChannelIndex];
					const FString ChannelLabel = FString::Printf(TEXT("%s/Channel%d"), *SectionLabel, ChannelIndex);
					TestTrue(ChannelLabel + TEXT(": default"), Channel->GetDefault() == ChannelSnapshot.Default);
					const auto ChannelData = Channel->GetData();
					if (!TestEqual(ChannelLabel + TEXT(": key count"), ChannelData.GetTimes().Num(), ChannelSnapshot.Times.Num()))
					{
						return false;
					}
					for (int32 KeyIndex = 0; KeyIndex < ChannelSnapshot.Times.Num(); ++KeyIndex)
					{
						TestTrue(ChannelLabel + TEXT(": key time"), ChannelData.GetTimes()[KeyIndex] == ChannelSnapshot.Times[KeyIndex]);
						TestTrue(ChannelLabel + TEXT(": key value and interpolation"), ChannelData.GetValues()[KeyIndex] == ChannelSnapshot.Values[KeyIndex]);
					}
				}
			}
		}
	}
	return true;
}

// 1. Publish animation before assigning its frame mirror, then undo and change the character configuration.
// 2. Verify the retained cache and compatibility guard play after undo and block incompatible motion.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterPublicationUndoTest,
	"Animation.AnimGenOffline.Core.Character.Playback.PublicationAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterPublicationUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	Tests::FCharacterPlaybackFixture Fixture;
	if (!GEditor || !Fixture.Initialize(*this, false))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	AActor* Actor = Fixture.ResolveActor();
	USkeletalMeshComponent* Main = Section && Actor ? Section->GetMainMeshLocator().ResolveComponent(*Actor) : nullptr;
	USkeletalMesh* Mesh = Main ? Main->GetSkeletalMeshAsset() : nullptr;
	if (!Section || !Actor || !Mesh)
	{
		return false;
	}
	FAnimGenOfflineFrameData CommittedData = Section->GetFrameData();
	UAnimSequence* Animation = NewObject<UAnimSequence>(Section);
	CommittedData.ToAnimSequence(Mesh, *Animation);
	Animation->WaitOnExistingCompression();
	Section->SetFrameData(FAnimGenOfflineFrameData());
	{
		FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "PublishCharacterAnimation", "Publish character animation"));
		Section->Modify();
		Section->SetAnimSequence(*Animation, CommittedData.CharacterIdentity);
		const UAnimGenOfflineCharacterCondition* Condition = Cast<UAnimGenOfflineCharacterCondition>(Section->ConditionContainer.Condition);
		if (!Condition)
		{
			AddError(TEXT("Publication must install a character condition."));
			return false;
		}
		TestTrue(TEXT("Publication uses committed data before the frame mirror is assigned"), Condition->MatchesActor(*Actor));
		TestEqual(TEXT("The cache stores the committed identity"), Section->GetAnimSequenceCharacterIdentity(), CommittedData.CharacterIdentity);
		Section->SetFrameData(MoveTemp(CommittedData));
	}
	if (!GEditor->UndoTransaction())
	{
		AddError(TEXT("The first animation publication could not be undone."));
		return false;
	}
	TestTrue(TEXT("Undo retains the nontransactional animation cache"), Section->GetAnimSequence() == Animation);
	TestFalse(TEXT("Undo restores the empty frame mirror"), Section->GetFrameData().IsValid());
	const UAnimGenOfflineCharacterCondition* RestoredCondition = Cast<UAnimGenOfflineCharacterCondition>(Section->ConditionContainer.Condition);
	if (!RestoredCondition)
	{
		AddError(TEXT("Undo must restore the guard retained by the animation cache."));
		return false;
	}
	Actor = Fixture.ResolveActor();
	if (!Actor)
	{
		return false;
	}
	TestTrue(TEXT("Undo retains the animation's matching character identity"), RestoredCondition->MatchesActor(*Actor));
	FVector ActorPosition;
	FVector PelvisPosition;
	if (!Fixture.Evaluate(*this, FFrameNumber(0), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestTrue(TEXT("The retained cache evaluates after undo"), PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 20.0), 0.1));
	USkeletalMeshComponent* ChangedMesh = Section->GetMainMeshLocator().ResolveComponent(*Actor);
	USkeletalMesh* AlternateMesh = LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::QuinnMesh);
	if (!ChangedMesh || !AlternateMesh)
	{
		return false;
	}
	USkeletalMesh* OriginalMesh = ChangedMesh->GetSkeletalMeshAsset();
	ChangedMesh->SetSkeletalMeshAsset(AlternateMesh);
	if (!Fixture.Evaluate(*this, FFrameNumber(800), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestFalse(TEXT("Undo never leaves incompatible cached body animation unguarded"), PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 40.0), 0.1));
	ChangedMesh->SetSkeletalMeshAsset(OriginalMesh);
	return true;
}

// 1. Set up an owned rig, bake motion, clear the body cache, then change and restore target configuration.
// 2. Verify independent rig playback, guarded activation, saved keys, and preserved evaluation on rejection.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterRigGuardTest,
	"Animation.AnimGenOffline.Core.Character.Playback.OwnedRigIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterRigGuardTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("The Control Rig contains poses for a different Main Mesh configuration. Restore that configuration or replace the rig before editing."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	using namespace UE::AnimGenOffline;
	Tests::FCharacterPlaybackFixture Fixture;
	if (!Fixture.Initialize(*this, false))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	if (!Sequencer || !Section)
	{
		return false;
	}
	FText Error;
	if (!FAnimGenOfflineControlRigAuthoring::Setup(*Sequencer, Section->GetBindingGuid(), FSoftObjectPath(), Error))
	{
		AddError(Error.ToString());
		return false;
	}
	UMovieSceneControlRigParameterTrack* Track = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Section->GetBindingGuid());
	UMovieSceneSection* RigSection = Track && !Track->GetAllSections().IsEmpty() ? Track->GetAllSections()[0] : nullptr;
	const UAnimGenOfflineCharacterCondition* Condition = RigSection ? Cast<UAnimGenOfflineCharacterCondition>(RigSection->ConditionContainer.Condition) : nullptr;
	AActor* Actor = Fixture.ResolveActor();
	USkeletalMeshComponent* Main = Actor ? Section->GetMainMeshLocator().ResolveComponent(*Actor) : nullptr;
	USkeletalMesh* Mesh = Main ? Main->GetSkeletalMeshAsset() : nullptr;
	if (!Track || !RigSection || !Condition || !Actor || !Mesh)
	{
		AddError(TEXT("The owned rig requires its independent character guard."));
		return false;
	}
	TestNull(TEXT("The rig supports authoring before body generation"), Section->GetAnimSequence());
	TestTrue(TEXT("A compatible rig evaluates before generation"), Condition->MatchesActor(*Actor));
	TestFalse(TEXT("The rig condition does not require a body animation cache"), Condition->RequiresGeneratedAnimation());
	UAnimSequence* Animation = NewObject<UAnimSequence>(Section);
	Section->GetFrameData().ToAnimSequence(Mesh, *Animation);
	Animation->WaitOnExistingCompression();
	Section->SetAnimSequence(*Animation);
	const FFrameNumber Ticks[] = {FFrameNumber(0), FFrameNumber(800), FFrameNumber(1600)};
	if (!FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, MakeArrayView(Ticks), false, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	if (!FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Section->GetBindingGuid(), true))
	{
		AddError(TEXT("The compatible baked rig must activate."));
		return false;
	}
	Section->ClearAnimSequence();
	TestTrue(TEXT("Baked rig keys survive removal of the body cache"), Condition->MatchesActor(*Actor));
	FVector ActorPosition;
	FVector PelvisPosition;
	if (!Fixture.Evaluate(*this, FFrameNumber(800), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestTrue(TEXT("The compatible owned rig evaluates its baked pose without a body cache"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 40.0), 0.1));
	USkeletalMesh* AlternateMesh = LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::QuinnMesh);
	if (!Main || !AlternateMesh)
	{
		return false;
	}
	Main->SetSkeletalMeshAsset(AlternateMesh);
	TestFalse(TEXT("A changed character suppresses baked rig keys"), Condition->MatchesActor(*Actor));
	if (!Fixture.Evaluate(*this, FFrameNumber(1600), ActorPosition, PelvisPosition))
	{
		return false;
	}
	TestFalse(TEXT("An incompatible owned rig stops applying its next baked pose"),
		PelvisPosition.Equals(Fixture.ReferencePelvis + FVector(0.0, 0.0, 60.0), 0.1));
	const bool bWasDisabled = Track->IsEvalDisabled(false);
	TestFalse(TEXT("An incompatible baked rig cannot be activated for authoring"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Section->GetBindingGuid(), true));
	TestEqual(TEXT("Rejected activation preserves rig evaluation state"), Track->IsEvalDisabled(false), bWasDisabled);
	Main->SetSkeletalMeshAsset(Mesh);
	TestTrue(TEXT("Restoring configuration makes saved rig keys usable"), Condition->MatchesActor(*Actor));
	return true;
}

// 1. Adopt keyed user animation and bake into a separate generated rig section, then exercise key helpers and undo.
// 2. Verify protected ranges and user keys survive while incompatible generated keys remain guarded.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterAdoptedRigSectionTest,
	"Animation.AnimGenOffline.Core.Character.Playback.AdoptedRigKeyOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterAdoptedRigSectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	Tests::FCharacterPlaybackFixture Fixture;
	if (!GEditor || !Fixture.Initialize(*this))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	ULevelSequence* Sequence = Fixture.Sequence.GetLevelSequence();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	if (!Sequencer || !Sequence || !Section)
	{
		return false;
	}
	const FControlRigAssetStrongReference RigReference{TSubclassOf<UControlRig>(UFKControlRig::StaticClass())};
	UMovieSceneControlRigParameterTrack* Track = UControlRigSequencerEditorLibrary::AddControlRigToBinding(
		Sequence, RigReference, Section->GetMainMeshBinding().GetGuid(), nullptr, false, nullptr);
	UMovieSceneControlRigParameterSection* UserSection = Track && !Track->GetAllSections().IsEmpty() ? Cast<UMovieSceneControlRigParameterSection>(Track->GetAllSections()[0]) : nullptr;
	if (!Track || !UserSection)
	{
		return false;
	}
	AActor* RigActor = Fixture.ResolveActor();
	USkeletalMeshComponent* RigMesh = RigActor ? Section->GetMainMeshLocator().ResolveComponent(*RigActor) : nullptr;
	UFKControlRig* UserRig = Cast<UFKControlRig>(Track->GetControlRig());
	const TSharedPtr<IControlRigObjectBinding> RigBinding = UserRig ? UserRig->GetObjectBinding() : nullptr;
	if (!RigMesh || !UserRig || !RigBinding)
	{
		return false;
	}
	RigBinding->BindToObject(RigMesh);
	UserRig->Initialize();
	UserSection->RecreateWithThisControlRig(UserRig, true);
	const TArrayView<FMovieSceneFloatChannel*> Channels = UserSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	if (Channels.IsEmpty() || !Channels[0])
	{
		AddError(TEXT("The adopted rig fixture requires a float channel."));
		return false;
	}
	FMovieSceneFloatChannel* UserChannel = Channels[0];
	UserChannel->AddLinearKey(800, 3.0f);
	UserChannel->AddLinearKey(1600, 7.0f);
	const int32 OriginalSectionCount = Track->GetAllSections().Num();
	UMovieSceneCondition* UserCondition = UserSection->ConditionContainer.Condition;
	const TRange<FFrameNumber> UserRange = UserSection->GetRange();
	FText Error;
	if (!FAnimGenOfflineControlRigAuthoring::AdoptTrack(*Sequencer, Section->GetBindingGuid(), *Track, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	const FFrameNumber CrossingTicks[] = {FFrameNumber(0), FFrameNumber(2000)};
	TestFalse(TEXT("A generated range cannot cross protected keys between its requested samples"),
		FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, MakeArrayView(CrossingTicks), false, Error));
	TestEqual(TEXT("A rejected range creates no sections"), Track->GetAllSections().Num(), OriginalSectionCount);
	const FFrameNumber SafeTick(0);
	if (!FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, MakeArrayView(&SafeTick, 1), false, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	TestEqual(TEXT("Generated keys own a separate rig section"), Track->GetAllSections().Num(), OriginalSectionCount + 1);
	TestEqual(TEXT("The original user keys are preserved"), UserChannel->GetNumKeys(), 2);
	TestTrue(TEXT("The user section range is preserved"), UserSection->GetRange() == UserRange);
	TestTrue(TEXT("The user condition is preserved"), UserSection->ConditionContainer.Condition == UserCondition);
	const UAnimGenOfflineCharacterCondition* GeneratedCondition = nullptr;
	for (const UMovieSceneSection* Candidate : Track->GetAllSections())
	{
		if (Candidate && Candidate != UserSection)
		{
			GeneratedCondition = Cast<UAnimGenOfflineCharacterCondition>(Candidate->ConditionContainer.Condition);
		}
	}
	AActor* Actor = Fixture.ResolveActor();
	if (!GeneratedCondition || !Actor)
	{
		AddError(TEXT("Generated rig keys need a character condition separate from user sections."));
		return false;
	}
	TestTrue(TEXT("The generated rig section uses the captured character"), GeneratedCondition->MatchesActor(*Actor));
	UMovieSceneControlRigParameterSection* GeneratedSection = Cast<UMovieSceneControlRigParameterSection>(GeneratedCondition->GetOuter());
	UControlRig* Rig = Track->GetControlRig();
	if (!GeneratedSection || !Rig)
	{
		return false;
	}
	const TRange<FFrameNumber> GeneratedRange = GeneratedSection->GetRange();
	const TArrayView<FMovieSceneFloatChannel*> GeneratedChannels = GeneratedSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	if (GeneratedChannels.IsEmpty() || !GeneratedChannels[0])
	{
		return false;
	}
	GeneratedChannels[0]->AddLinearKey(SafeTick, -9999.0f);
	{
		const FScopedTransaction HelperTransaction(NSLOCTEXT("AnimGenOfflineTests", "KeyAdoptedGeneratedSection", "Key adopted generated section"));
		TestTrue(TEXT("General pose keying accepts the generated Override section"),
			FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Section->GetBindingGuid(), SafeTick, Rig));
		TestEqual(TEXT("General pose keying leaves user key count unchanged"), UserChannel->GetNumKeys(), 2);
		if (UserChannel->GetValues().Num() != 2)
		{
			return false;
		}
		TestEqual(TEXT("General pose keying preserves the first user key value"), UserChannel->GetValues()[0].Value, 3.0f);
		TestEqual(TEXT("General pose keying preserves the last user key value"), UserChannel->GetValues()[1].Value, 7.0f);
		const FFrameNumber ProtectedTick(1200);
		AddExpectedMessage(TEXT("KeyAllControlRigControls found no authoring Control Rig section"), ELogVerbosity::Warning);
		TestFalse(TEXT("General pose keying cannot fall back to an adopted user section"),
			FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Section->GetBindingGuid(), ProtectedTick, Rig));
		TestFalse(TEXT("Hold keys cannot fall back to an adopted user section"),
			FAnimGenOfflineEditorHelpers::KeyAllControlRigControlsAtEvaluatedTimes(*Sequencer, Section->GetBindingGuid(), MakeArrayView(&ProtectedTick, 1)));
		TestTrue(TEXT("Rejected general keying cannot expand the generated section"), GeneratedSection->GetRange() == GeneratedRange);
		const FFrameNumber CaptureTicks[] = {SafeTick, ProtectedTick};
		UMovieSceneControlRigParameterTrack* Tracks[] = {Track};
		FControlRigChannelValues CapturedValues;
		TestTrue(TEXT("General capture recognizes generated Override sections"),
			FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(MakeArrayView(Tracks), MakeArrayView(CaptureTicks), true, CapturedValues, true));
		if (CapturedValues.Sections.Num() != 1)
		{
			AddError(TEXT("General capture must include only the generated rig section."));
			return false;
		}
		const FControlRigChannelValues::FSectionValues& CapturedSection = CapturedValues.Sections[0];
		TestTrue(TEXT("Capture excludes the adopted user section"), CapturedSection.Section.Get() == GeneratedSection);
		bool bCapturedOutsideRange = false;
		for (int32 ValueIndex = CapturedSection.NumChannels; ValueIndex < CapturedSection.HasValue.Num(); ++ValueIndex)
		{
			bCapturedOutsideRange |= CapturedSection.HasValue[ValueIndex];
		}
		TestFalse(TEXT("Capture does not extrapolate generated keys into the user's range"), bCapturedOutsideRange);
		const TPair<FFrameNumber, FFrameNumber> UserMove[] = {{FFrameNumber(800), FFrameNumber(1600)}};
		TestFalse(TEXT("Moving target-pose keys cannot transfer adopted user keys"),
			FAnimGenOfflineEditorHelpers::MoveControlRigKeys(*Sequencer, Section->GetBindingGuid(), MakeArrayView(UserMove), {}, true));
		const TPair<FFrameNumber, FFrameNumber> ProtectedMove[] = {{SafeTick, ProtectedTick}};
		TestFalse(TEXT("Moving generated keys cannot expand into protected user animation"),
			FAnimGenOfflineEditorHelpers::MoveControlRigKeys(*Sequencer, Section->GetBindingGuid(), MakeArrayView(ProtectedMove), {}, true));
		TestEqual(TEXT("Rejected key transfer preserves user key count"), UserChannel->GetNumKeys(), 2);
		TestTrue(TEXT("Rejected key transfer preserves generated section range"), GeneratedSection->GetRange() == GeneratedRange);
	}
	if (!GEditor->UndoTransaction())
	{
		AddError(TEXT("The general helper keying transaction could not be undone."));
		return false;
	}
	TestEqual(TEXT("Undoing helper keying retains the earlier generated section"), Track->GetAllSections().Num(), OriginalSectionCount + 1);
	Actor = Fixture.ResolveActor();
	if (!Actor)
	{
		return false;
	}
	USkeletalMeshComponent* Main = Section->GetMainMeshLocator().ResolveComponent(*Actor);
	USkeletalMesh* AlternateMesh = LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::QuinnMesh);
	if (!Main || !AlternateMesh)
	{
		return false;
	}
	Main->SetSkeletalMeshAsset(AlternateMesh);
	TestFalse(TEXT("A target change suppresses only the generated rig section"), GeneratedCondition->MatchesActor(*Actor));
	AddExpectedMessage(TEXT("KeyAllControlRigControls found no authoring Control Rig section"), ELogVerbosity::Warning);
	TestFalse(TEXT("General keying rejects an incompatible generated rig section"),
		FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Section->GetBindingGuid(), SafeTick, Rig));
	TestTrue(TEXT("A target change leaves the user section condition intact"), UserSection->ConditionContainer.Condition == UserCondition);
	if (!GEditor->UndoTransaction())
	{
		AddError(TEXT("The generated rig section insertion could not be undone."));
		return false;
	}
	TestEqual(TEXT("Undo removes only the newly owned generated section"), Track->GetAllSections().Num(), OriginalSectionCount);
	const TArrayView<FMovieSceneFloatChannel*> RestoredChannels = UserSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	if (RestoredChannels.IsEmpty() || !RestoredChannels[0])
	{
		return false;
	}
	TestEqual(TEXT("Undo preserves the original user keys"), RestoredChannels[0]->GetNumKeys(), 2);
	return true;
}

#endif
