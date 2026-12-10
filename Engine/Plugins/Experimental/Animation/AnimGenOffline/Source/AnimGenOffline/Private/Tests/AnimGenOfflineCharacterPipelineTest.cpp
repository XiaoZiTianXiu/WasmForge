// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineCharacterPipelineTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "ControlRigObjectBinding.h"
#include "AnimGenOfflineCharacterSampling.h"
#include "AnimGenOfflineComponentLocator.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRigAssetReference.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Retargeter/IKRetargeter.h"
#include "Rigs/FKControlRig.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "Sections/MovieSceneSubSection.h"
#include "Selection.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::AnimGenOffline::Tests
{
	struct FCharacterPipelineFixture
	{
		FAnimGenOfflineTestLevelSequence Sequence{TEXT("LS_CharacterPipeline")};
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<USkeletalMeshComponent> MainMesh;
		TWeakObjectPtr<USkeletalMeshComponent> SecondaryMesh;
		bool bRegisteredGenerator = false;

		~FCharacterPipelineFixture()
		{
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const TWeakObjectPtr<UAnimGenOfflinePoseGenerator> Generator = Section ? Section->GetPoseGenerator() : nullptr;
			{
				const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
				if (Sequencer)
				{
					Sequencer->EmptySelection();
				}
			}
			AActor* Instance = Actor.Get();
			UEditorEngine* Editor = GEditor;
			if (Editor && Instance)
			{
				bool bSelectionChanged = false;
				USelection* ComponentSelection = Editor->GetSelectedComponents();
				if (ComponentSelection)
				{
					TArray<UActorComponent*> SelectedComponents;
					ComponentSelection->GetSelectedObjects(SelectedComponents);
					for (UActorComponent* Component : SelectedComponents)
					{
						if (Component && Component->GetOwner() == Instance)
						{
							Editor->SelectComponent(Component, false, false, true);
							bSelectionChanged = true;
						}
					}
				}
				if (Instance->IsSelected())
				{
					Editor->SelectActor(Instance, false, false, true);
					bSelectionChanged = true;
				}
				if (bSelectionChanged)
				{
					Editor->NoteSelectionChange();
				}
			}
			Sequence.Close();
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (Module && bRegisteredGenerator)
			{
				Module->GetRegistry().RemovePoseGeneratorEditorInstance(Generator.Get());
				Module->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflinePipelineTestGenerator::StaticClass());
			}
			UWorld* World = Instance ? Instance->GetWorld() : nullptr;
			if (Instance && World)
			{
				World->DestroyActor(Instance);
			}
		}

		bool Initialize(FAutomationTestBase& Test, const TCHAR* MeshPath = TestAssetPaths::MannyMesh, double Scale = 1.0)
		{
			FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry().RegisterPoseGenerator(
				UAnimGenOfflinePipelineTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			bRegisteredGenerator = true;
			const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
			UWorld* World = Sequencer ? FAnimGenOfflineEditorHelpers::GetSequencerWorld(*Sequencer) : nullptr;
			USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, MeshPath);
			if (!Sequencer || !World || !Mesh)
			{
				Test.AddError(TEXT("The pipeline test requires a sequence, world and skeletal mesh"));
				return false;
			}
			AActor* Instance = World->SpawnActor<AActor>();
			if (!Instance)
			{
				return false;
			}
			Actor = Instance;
			USceneComponent* Root = NewObject<USceneComponent>(Instance, TEXT("CharacterRoot"));
			Instance->SetRootComponent(Root);
			Instance->AddInstanceComponent(Root);
			Root->RegisterComponent();
			Instance->SetActorTransform(FTransform(FRotator(0.0, 37.0, 0.0), FVector(300.0, -200.0, 50.0), FVector(Scale)));
			USkeletalMeshComponent* Secondary = NewObject<USkeletalMeshComponent>(Instance, TEXT("Secondary"));
			Instance->AddInstanceComponent(Secondary);
			Secondary->SetupAttachment(Root);
			Secondary->SetSkeletalMesh(Mesh);
			Secondary->RegisterComponent();
			SecondaryMesh = Secondary;
			USkeletalMeshComponent* Main = NewObject<USkeletalMeshComponent>(Instance, TEXT("MainBody"));
			Instance->AddInstanceComponent(Main);
			Main->SetupAttachment(Root);
			Main->SetRelativeTransform(FTransform(FRotator(0.0, -90.0, 0.0), FVector(40.0, -25.0, 75.0)));
			Main->SetSkeletalMesh(Mesh);
			Main->SetVisibility(false);
			Main->RegisterComponent();
			MainMesh = Main;
			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
			Input.ExistingActor = Instance;
			Input.bAdoptExistingActor = true;
			Input.bCreateSpline = false;
			Input.bAddTransformTrack = false;
			Input.bSetupLayeredControlRig = false;
			Input.bCreateDefaultPoseGenerator = false;
			Input.PoseGenerator = NewObject<UAnimGenOfflinePipelineTestGenerator>();
			if (!Input.MainMesh.InitializeFromComponent(*Instance, *Main) ||
				!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Creation))
			{
				Test.AddError(Input.Error.ToString());
				return false;
			}
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			if (!Section)
			{
				return false;
			}
			Section->SetRange(TRange<FFrameNumber>(0, 2400));
			return true;
		}

		bool SetReferenceFrames(FAutomationTestBase& Test, USkeletalMesh& Mesh, bool bActorMovement = false)
		{
			const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			USkeletalMeshComponent* Main = MainMesh.Get();
			if (!Sequencer || !Section || !Main)
			{
				return false;
			}
			const FReferenceSkeleton& Reference = Mesh.GetRefSkeleton();
			TArray<FName> BoneNames;
			BoneNames.Reserve(Reference.GetNum());
			for (int32 BoneIndex = 0; BoneIndex < Reference.GetNum(); ++BoneIndex)
			{
				BoneNames.Add(Reference.GetBoneName(BoneIndex));
			}
			FAnimGenOfflineFrameData Data(3, BoneNames, FFrameRate(30, 1));
			for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
			{
				for (int32 BoneIndex = 0; BoneIndex < Reference.GetNum(); ++BoneIndex)
				{
					Data.SetBoneTransform(FrameIndex, BoneIndex, Reference.GetRefBonePose()[BoneIndex]);
				}
			}
			TArray<FTransform> Trajectory;
			Trajectory.Init(Main->GetComponentTransform(), 3);
			Data.SetTrajectoryTransforms(Trajectory);
			Data.SetTrajectoryDrivesActor(bActorMovement);
			FText Error;
			if (!FAnimGenOfflineCharacterContext::GetIdentity(*Section, *Sequencer, Data.CharacterIdentity, Error))
			{
				Test.AddError(Error.ToString());
				return false;
			}
			Section->GetFrameData() = MoveTemp(Data);
			return true;
		}

		UAnimSequence* CreateReferenceAnimation(FAutomationTestBase& Test)
		{
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			USkeletalMeshComponent* Main = MainMesh.Get();
			USkeletalMesh* Mesh = Main ? Main->GetSkeletalMeshAsset() : nullptr;
			if (!Section || !Mesh || !SetReferenceFrames(Test, *Mesh))
			{
				return nullptr;
			}
			UAnimSequence* Animation = NewObject<UAnimSequence>(Section);
			Section->GetFrameData().ToAnimSequence(Mesh, *Animation);
			Animation->WaitOnExistingCompression();
			Section->SetAnimSequence(*Animation);
			return Animation;
		}
	};
}

// 1. Adopt a keyed Main Mesh rig, attempt protected range baking, and introduce a competing body driver.
// 2. Verify ownership and keys survive rejection and activation succeeds after conflict removal.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineExplicitRigAdoptionTest, "Animation.AnimGenOffline.Core.CharacterPipeline.RigAdoptionAndConflicts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineExplicitRigAdoptionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	Tests::FCharacterPipelineFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	ULevelSequence* Sequence = Fixture.Sequence.GetLevelSequence();
	UMovieScene* MovieScene = Fixture.Sequence.GetMovieScene();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	UAnimGenOfflineGeneratorTrack* GeneratorTrack = Fixture.Creation.GeneratorTrack.Get();
	if (!Sequencer || !Sequence || !MovieScene || !Section || !GeneratorTrack)
	{
		return false;
	}
	const FGuid Binding = Section->GetBindingGuid();
	const FGuid MainBinding = Section->GetMainMeshBinding().GetGuid();
	const FControlRigAssetStrongReference Reference{TSubclassOf<UControlRig>(UFKControlRig::StaticClass())};
	UMovieSceneControlRigParameterTrack* RigTrack = UControlRigSequencerEditorLibrary::AddControlRigToBinding(Sequence, Reference, MainBinding, nullptr, false, nullptr);
	if (!RigTrack || RigTrack->GetAllSections().IsEmpty())
	{
		AddError(TEXT("The Main Mesh needs a test Control Rig"));
		return false;
	}
	UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(RigTrack->GetAllSections()[0]);
	if (!RigSection)
	{
		return false;
	}
	USkeletalMeshComponent* RigMesh = Fixture.MainMesh.Get();
	UFKControlRig* UserRig = Cast<UFKControlRig>(RigTrack->GetControlRig());
	const TSharedPtr<IControlRigObjectBinding> RigBinding = UserRig ? UserRig->GetObjectBinding() : nullptr;
	if (!RigMesh || !UserRig || !RigBinding)
	{
		return false;
	}
	RigBinding->BindToObject(RigMesh);
	UserRig->Initialize();
	RigSection->RecreateWithThisControlRig(UserRig, true);
	const TArrayView<FMovieSceneFloatChannel*> Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	if (Channels.IsEmpty() || !Channels[0])
	{
		AddError(TEXT("The test Control Rig needs a keyed channel"));
		return false;
	}
	Channels[0]->AddLinearKey(800, 3.0f);
	Channels[0]->AddLinearKey(1600, 7.0f);
	const int32 NumKeys = Channels[0]->GetNumKeys();
	const bool bRigDisabled = RigTrack->IsEvalDisabled(false);
	FText Error;
	TestNull(TEXT("An explicit target never silently adopts an existing rig"), FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*Sequencer, Binding));
	if (!TestTrue(TEXT("The user can explicitly adopt the Main Mesh rig"), FAnimGenOfflineControlRigAuthoring::AdoptTrack(*Sequencer, Binding, *RigTrack, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("The rig is associated"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Binding) == RigTrack);
	TestFalse(TEXT("The adopted rig remains user owned"), FAnimGenOfflineControlRigAuthoring::OwnsTrack(RigTrack));
	TestEqual(TEXT("Adoption preserves rig evaluation"), RigTrack->IsEvalDisabled(false), bRigDisabled);
	TestEqual(TEXT("Adoption preserves existing keys"), Channels[0]->GetNumKeys(), NumKeys);
	UAnimSequence* Animation = Fixture.CreateReferenceAnimation(*this);
	if (!Animation)
	{
		return false;
	}
	const FFrameNumber ProtectedTick(1200);
	TestFalse(TEXT("Baking into an adopted keyed range is rejected"), FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, MakeArrayView(&ProtectedTick, 1), false, Error));
	TestEqual(TEXT("Rejected baking preserves the keys"), Channels[0]->GetNumKeys(), NumKeys);
	UMovieSceneSkeletalAnimationTrack* Conflict = MovieScene->AddTrack<UMovieSceneSkeletalAnimationTrack>(MainBinding);
	if (!Conflict)
	{
		return false;
	}
	Conflict->AddNewAnimation(0, Animation);
	const bool bGeneratorDisabled = GeneratorTrack->IsEvalDisabled(false);
	TestFalse(TEXT("Activating generated motion rejects a competing body driver"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false));
	TestEqual(TEXT("Rejected activation preserves rig evaluation"), RigTrack->IsEvalDisabled(false), bRigDisabled);
	TestEqual(TEXT("Rejected activation preserves generator evaluation"), GeneratorTrack->IsEvalDisabled(false), bGeneratorDisabled);
	MovieScene->RemoveTrack(*Conflict);
	TestTrue(TEXT("Generated motion activates after removing the conflict"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false));
	return true;
}

// 1. Create parent, child, and sibling sequences with different tick rates and overlapping body drivers.
// 2. Verify root time overlap detects conflicts without changing ranges while disabled drivers are accepted.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineHierarchyDriverConflictTest, "Animation.AnimGenOffline.Core.CharacterPipeline.HierarchyDriverConflicts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineHierarchyDriverConflictTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("EnsureDependenciesAreLoaded: \\[ConditionalPostLoad Dependency\\] /Engine/Transient\\.LS_CharacterDriver(?:Child|Sibling)_[0-9]+[^\\r\\n]*\\.AnimSequence_[0-9]+\\.AssetImportData"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

	using namespace UE::AnimGenOffline;
	Tests::FCharacterPipelineFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	ULevelSequence* RootSequence = Fixture.Sequence.GetLevelSequence();
	UMovieScene* RootMovieScene = Fixture.Sequence.GetMovieScene();
	UAnimGenOfflineGeneratorSection* RootSection = Fixture.Creation.GeneratorSection.Get();
	UAnimGenOfflineGeneratorTrack* RootGeneratorTrack = Fixture.Creation.GeneratorTrack.Get();
	UAnimSequence* Animation = Fixture.CreateReferenceAnimation(*this);
	if (!Sequencer || !RootSequence || !RootMovieScene || !RootSection || !RootGeneratorTrack || !Animation)
	{
		return false;
	}
	TStrongObjectPtr<ULevelSequence> ChildSequence(DuplicateObject<ULevelSequence>(RootSequence, GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), ULevelSequence::StaticClass(), TEXT("LS_CharacterDriverChild"))));
	UMovieScene* ChildMovieScene = ChildSequence ? ChildSequence->GetMovieScene() : nullptr;
	if (!ChildMovieScene)
	{
		return false;
	}
	UAnimGenOfflineGeneratorTrack* ChildGeneratorTrack = ChildMovieScene->FindTrack<UAnimGenOfflineGeneratorTrack>(Fixture.Creation.MainActorBinding);
	UAnimGenOfflineGeneratorSection* ChildSection = ChildGeneratorTrack && !ChildGeneratorTrack->GetAllSections().IsEmpty()
		? Cast<UAnimGenOfflineGeneratorSection>(ChildGeneratorTrack->GetAllSections()[0]) : nullptr;
	if (!ChildGeneratorTrack || !ChildSection)
	{
		return false;
	}
	RootMovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	RootMovieScene->SetPlaybackRange(0, 24000);
	ChildMovieScene->SetTickResolutionDirectly(FFrameRate(48000, 1));
	ChildMovieScene->SetPlaybackRange(0, 4800);
	ChildSection->SetRange(TRange<FFrameNumber>(0, 4800));
	RootGeneratorTrack->SetEvalDisabled(true);
	TStrongObjectPtr<ULevelSequence> SiblingSequence(DuplicateObject<ULevelSequence>(ChildSequence.Get(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), ULevelSequence::StaticClass(), TEXT("LS_CharacterDriverSibling"))));
	UMovieScene* SiblingMovieScene = SiblingSequence ? SiblingSequence->GetMovieScene() : nullptr;
	if (!SiblingMovieScene)
	{
		return false;
	}
	UAnimGenOfflineGeneratorTrack* SiblingGeneratorTrack = SiblingMovieScene->FindTrack<UAnimGenOfflineGeneratorTrack>(Fixture.Creation.MainActorBinding);
	if (!SiblingGeneratorTrack)
	{
		return false;
	}
	SiblingMovieScene->RemoveTrack(*SiblingGeneratorTrack);
	const FGuid MainBinding = RootSection->GetMainMeshBinding().GetGuid();
	UMovieSceneSkeletalAnimationTrack* ParentDriver = RootMovieScene->AddTrack<UMovieSceneSkeletalAnimationTrack>(MainBinding);
	UMovieSceneSkeletalAnimationTrack* SiblingDriver = SiblingMovieScene->AddTrack<UMovieSceneSkeletalAnimationTrack>(MainBinding);
	UMovieSceneSubTrack* SubTrack = RootMovieScene->AddTrack<UMovieSceneSubTrack>();
	if (!ParentDriver || !SiblingDriver || !SubTrack)
	{
		return false;
	}
	UMovieSceneSection* ParentAnimation = ParentDriver->AddNewAnimation(0, Animation);
	UMovieSceneSection* SiblingAnimation = SiblingDriver->AddNewAnimation(0, Animation);
	UMovieSceneSubSection* ChildSubSection = SubTrack->AddSequence(ChildSequence.Get(), 4800, 2400);
	UMovieSceneSubSection* SiblingSubSection = SubTrack->AddSequence(SiblingSequence.Get(), 7200, 2400);
	if (!ParentAnimation || !SiblingAnimation || !ChildSubSection || !SiblingSubSection)
	{
		return false;
	}
	ParentAnimation->SetRange(TRange<FFrameNumber>(1200, 1800));
	SiblingAnimation->SetRange(TRange<FFrameNumber>(0, 4800));
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	Sequencer->FocusSequenceInstance(*ChildSubSection);
	Sequencer->SetGlobalTime(FFrameTime(5000));
	Sequencer->ForceEvaluate();
	FText Error;
	TestTrue(TEXT("Different local tick rates and adjacent root ranges do not conflict"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*ChildSection, *Sequencer, Error));
	const TRange<FFrameNumber> ChildRange = ChildSection->GetRange();
	const TRange<FFrameNumber> SiblingRange = SiblingAnimation->GetRange();
	ParentAnimation->SetRange(TRange<FFrameNumber>(5200, 5600));
	TestFalse(TEXT("An overlapping parent body driver is rejected while focused on a child"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*ChildSection, *Sequencer, Error));
	TestTrue(TEXT("Parent conflict diagnostics identify the sequence"), Error.ToString().Contains(RootSequence->GetName()));
	TestTrue(TEXT("Driver validation preserves the generated range"), ChildSection->GetRange() == ChildRange);
	TestTrue(TEXT("Driver validation preserves user animation range"), ParentAnimation->GetRange() == TRange<FFrameNumber>(5200, 5600));
	ParentDriver->SetEvalDisabled(true);
	TestTrue(TEXT("A disabled parent body driver does not conflict"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*ChildSection, *Sequencer, Error));
	ParentDriver->SetEvalDisabled(false);
	ParentAnimation->SetRange(TRange<FFrameNumber>(1200, 1800));
	SiblingSubSection->SetRange(TRange<FFrameNumber>(6000, 8400));
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	Sequencer->ForceEvaluate();
	TestFalse(TEXT("An overlapping sibling body driver is rejected"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*ChildSection, *Sequencer, Error));
	TestTrue(TEXT("Sibling conflict diagnostics identify the sequence"), Error.ToString().Contains(SiblingSequence->GetName()));
	TestTrue(TEXT("Sibling conflict rejection preserves its animation range"), SiblingAnimation->GetRange() == SiblingRange);
	SiblingSubSection->SetIsActive(false);
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	Sequencer->ForceEvaluate();
	TestTrue(TEXT("Inactive sibling subsections do not conflict"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*ChildSection, *Sequencer, Error));
	SiblingSubSection->SetIsActive(true);
	SiblingSubSection->SetRange(TRange<FFrameNumber>(7200, 9600));
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	Sequencer->ForceEvaluate();
	TestTrue(TEXT("Moving the sibling outside the generated root range resolves the conflict"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*ChildSection, *Sequencer, Error));
	return true;
}

// 1. Play secondary animation and sample transforms and rig poses from the hidden Main Mesh.
// 2. Verify the secondary clock, playhead, post process setting, and sampled bone counts are preserved.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineSecondarySamplingClockTest, "Animation.AnimGenOffline.Core.CharacterPipeline.SamplingPreservesSecondaryClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineSecondarySamplingClockTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	Tests::FCharacterPipelineFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	UAnimSequence* Animation = Fixture.CreateReferenceAnimation(*this);
	USkeletalMeshComponent* Secondary = Fixture.SecondaryMesh.Get();
	USkeletalMeshComponent* Main = Fixture.MainMesh.Get();
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	if (!Animation || !Secondary || !Main || !Sequencer || !Section)
	{
		return false;
	}
	Secondary->PlayAnimation(Animation, true);
	Secondary->SetPosition(0.025f, false);
	UAnimSingleNodeInstance* SingleNode = Secondary->GetSingleNodeInstance();
	if (!SingleNode)
	{
		return false;
	}
	const float InitialPosition = SingleNode->GetCurrentTime();
	const FFrameTime InitialTime = Sequencer->GetLocalTime().Time;
	const bool bPostProcessDisabled = Main->GetDisablePostProcessBlueprint();
	TArray<FFrameNumber> Ticks = {0, 800, 1600};
	TArray<FTransform> Frames;
	FText Error;
	if (!TestTrue(TEXT("Main Mesh trajectory sampling succeeds"), FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(*Section, *Sequencer, FFrameRate(30, 1), Ticks, Frames, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestEqual(TEXT("Trajectory sampling does not advance secondary animation"), SingleNode->GetCurrentTime(), InitialPosition);
	TArray<FTransform> Poses;
	TArray<FName> BoneNames;
	TestTrue(TEXT("Rig sampling uses the explicit hidden Main Mesh"), SampleCharacterRigPoses(*Section, *Sequencer, Ticks, Frames, Poses, BoneNames, Error));
	TestEqual(TEXT("Rig sampling does not advance secondary animation"), SingleNode->GetCurrentTime(), InitialPosition);
	TestEqual(TEXT("Sampling restores the playhead"), Sequencer->GetLocalTime().Time, InitialTime);
	TestEqual(TEXT("Sampling restores the post process setting"), Main->GetDisablePostProcessBlueprint(), bPostProcessDisabled);
	TestEqual(TEXT("Every rig sample includes the Main Mesh bones"), Poses.Num(), Ticks.Num() * BoneNames.Num());
	return true;
}

// 1. Capture world pose constraints from a scaled offset character and reverse retarget them.
// 2. Verify the retained constraint keeps the predicted Main Mesh root pivot scale.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineReversePivotScaleTest, "Animation.AnimGenOffline.Core.CharacterPipeline.ReverseRetargetPivotScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineReversePivotScaleTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	Tests::FCharacterPipelineFixture Fixture;
	if (!Fixture.Initialize(*this, Tests::TestAssetPaths::UEFNMannequinMesh, 2.0))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequence.GetSequencer();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Creation.GeneratorSection.Get();
	USkeletalMeshComponent* Main = Fixture.MainMesh.Get();
	USkeletalMesh* CharacterMesh = Main ? Main->GetSkeletalMeshAsset() : nullptr;
	TStrongObjectPtr<USkeletalMesh> GenerationMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	USkeletalMesh* Generation = GenerationMesh.Get();
	if (!Sequencer || !Section || !Main || !CharacterMesh || !Generation || !Fixture.SetReferenceFrames(*this, *Generation, true))
	{
		return false;
	}
	FAnimGenOfflineRetargetCache Cache;
	const FAnimGenOfflineRetargetPair* Pair = Cache.GetOrBuild(Generation, CharacterMesh, {});
	if (!Pair || !Pair->bIsValid || !Pair->ReverseRetargeter)
	{
		AddError(TEXT("The test needs a reverse retargeter"));
		return false;
	}
	Section->GetReverseRetargeter() = Pair->ReverseRetargeter;
	FAnimGenOfflineTargetPoseData Captured;
	const FReferenceSkeleton& Reference = CharacterMesh->GetRefSkeleton();
	TArray<FTransform> ComponentPose;
	ComponentPose.SetNum(Reference.GetNum());
	Captured.BoneNames.Reserve(Reference.GetNum());
	FAnimGenOfflineTargetPoseKeyframe& Key = Captured.PoseKeyframes.AddDefaulted_GetRef();
	Key.KeyTick = 800;
	Key.FrameIndex = 1;
	Key.bHasActorTransform = true;
	Key.bAnchorFromGeneratedMotion = true;
	Key.ActorTransform = Main->GetComponentTransform();
	Key.BonePositions.Reserve(Reference.GetNum());
	Key.BoneRotations.Reserve(Reference.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < Reference.GetNum(); ++BoneIndex)
	{
		Captured.BoneNames.Add(Reference.GetBoneName(BoneIndex));
		const int32 ParentIndex = Reference.GetParentIndex(BoneIndex);
		ComponentPose[BoneIndex] = ParentIndex == INDEX_NONE ? Reference.GetRefBonePose()[BoneIndex]
			: Reference.GetRefBonePose()[BoneIndex] * ComponentPose[ParentIndex];
		const FTransform WorldBone = ComponentPose[BoneIndex] * Key.ActorTransform;
		Key.BonePositions.Add(FVector3f(WorldBone.GetTranslation()));
		Key.BoneRotations.Add(FQuat4f(WorldBone.GetRotation()));
	}
	Section->SetTargetPoseData(MoveTemp(Captured));
	FAnimGenOfflineTargetPoseData Retargeted;
	FText Error;
	if (!TestTrue(TEXT("Scaled pose constraints reverse retarget after generation"), GetGenerationSpaceTargetPoseData(*Section, *Sequencer, Retargeted, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	if (!TestEqual(TEXT("The reverse retarget retains the constraint"), Retargeted.PoseKeyframes.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("The predicted root pivot retains Main Mesh world scale"), Retargeted.PoseKeyframes[0].ActorTransform.GetScale3D().Equals(FVector(2.0)));
	return true;
}

#endif
