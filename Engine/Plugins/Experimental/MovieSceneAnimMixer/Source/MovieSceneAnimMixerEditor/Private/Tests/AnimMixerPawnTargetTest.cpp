// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AnimMixerSequenceParityFixture.h"

#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SequencerMixerTarget.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "AnimationGraphSchema.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Component/AnimNextComponent.h"
#include "EdGraph/EdGraph.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/UAFSystemAssetData.h"
#include "MovieSceneAnimMixerSettings.h"
#include "MovieSceneRootMotionSection.h"
#include "MovieSceneRootMotionTargetDecoration.h"
#include "Param/ParamType.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Systems/MovieSceneAnimBlueprintTargetSystem.h"
#include "Systems/MovieSceneAnimNextTargetSystem.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"
#include "UAF/AnimNodes/UAFOverrideAssetSlotNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "UObject/StrongObjectPtr.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

namespace UE::MovieScene::Tests::PawnTarget
{

static constexpr int32 FirstFrame = 5;
static constexpr int32 NumFrames = 4;

/** Restores the backend selection a test changes, whatever it ends on. */
struct FScopedBackend
{
	int32 Previous = 0;

	explicit FScopedBackend(bool bUseAnimOps)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(GUseAnimOpsCVarName))
		{
			Previous = CVar->GetInt();
		}
		SetAnimMixerBackend(bUseAnimOps);
	}

	~FScopedBackend()
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(GUseAnimOpsCVarName))
		{
			CVar->Set(Previous, ECVF_SetByCode);
		}
	}
};

/**
 * The skeleton of the mesh the fixture spawns.
 *
 * Blueprint and system compiles can collect garbage, and the fixture's transient sequence is not
 * rooted, so anything compiled is built from this before the fixture is set up.
 */
static USkeleton* LoadTestSkeleton()
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	return Mesh ? Mesh->GetSkeleton() : nullptr;
}

/** The pose an animation alone produces at a time, in the mesh's bone order. */
static TArray<FTransform> SampleAnimation(const UAnimSequence* Anim, const USkeletalMeshComponent* Component, double Time)
{
	TArray<FTransform> Pose;
	const int32 NumBones = Component->GetSkeletalMeshAsset()->GetRefSkeleton().GetNum();
	Pose.SetNum(NumBones);

	const FAnimExtractContext Context(Time);
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		Anim->GetBoneTransform(Pose[Bone], FSkeletonPoseBoneIndex(Bone), Context, false);
	}
	return Pose;
}

/** Reports the first bone where a pose read off the mesh differs from the one expected. */
static bool PosesMatch(FAutomationTestBase& Test, const TArray<FTransform>& Actual, const TArray<FTransform>& Expected, const FString& Context)
{
	if (Actual.Num() != Expected.Num() || Actual.IsEmpty())
	{
		Test.AddError(FString::Printf(TEXT("%s: read %d bones, expected %d."), *Context, Actual.Num(), Expected.Num()));
		return false;
	}

	for (int32 Bone = 0; Bone < Actual.Num(); ++Bone)
	{
		const bool bTranslationMatches = Actual[Bone].GetTranslation().Equals(Expected[Bone].GetTranslation(), GPositionTolerance);
		const bool bRotationMatches = (1.0 - FMath::Abs(Actual[Bone].GetRotation() | Expected[Bone].GetRotation())) <= GRotationTolerance;
		if (!bTranslationMatches || !bRotationMatches)
		{
			Test.AddError(FString::Printf(TEXT("%s: bone %d is %s, expected the sequence's animation, %s."),
				*Context, Bone, *Actual[Bone].ToString(), *Expected[Bone].ToString()));
			return false;
		}
	}
	return true;
}

/** Evaluates the sequence at a frame, then runs the world once so the actor's own animation picks the result up. */
static TArray<FTransform> EvaluateAndTickWorld(FMixerSequenceFixture& Fixture, int32 FrameNumber)
{
	FMovieSceneRootEvaluationTemplateInstance& Template = Fixture.Player->GetEvaluationTemplate();
	TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();

	const FFrameRate Rate(FMixerSequenceFixture::TickResolution, 1);
	const FFrameTime Time(FFrameNumber(FrameNumber * (FMixerSequenceFixture::TickResolution / FMixerSequenceFixture::DisplayRate)));
	FMovieSceneContext Context(FMovieSceneEvaluationRange(Time, Rate), EMovieScenePlayerStatus::Playing);
	Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
	Runner->Flush();

	// A tick function runs once per engine frame, and no engine frame passes inside a test
	++GFrameCounter;
	Fixture.World->Tick(LEVELTICK_All, 1.0f / FMixerSequenceFixture::DisplayRate);

	// UAF writes a mesh's component space pose, so the bone space one is derived from it
	const USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();
	const TArray<FTransform>& ComponentSpace = Component->GetComponentSpaceTransforms();
	const FReferenceSkeleton& RefSkeleton = Component->GetSkeletalMeshAsset()->GetRefSkeleton();

	TArray<FTransform> BoneSpace;
	BoneSpace.SetNum(ComponentSpace.Num());
	for (int32 Bone = 0; Bone < ComponentSpace.Num(); ++Bone)
	{
		const int32 Parent = RefSkeleton.GetParentIndex(Bone);
		BoneSpace[Bone] = Parent == INDEX_NONE
			? ComponentSpace[Bone]
			: ComponentSpace[Bone].GetRelativeTransform(ComponentSpace[Parent]);
	}
	return BoneSpace;
}

/** Checks that the actor plays the sequence's animation frame by frame, rather than its own or a reference pose. */
static void ExpectPlaysSequence(
	FAutomationTestBase& Test,
	FMixerSequenceFixture& Fixture,
	const UAnimSequence* Anim,
	TFunctionRef<TArray<FTransform>(int32)> EvaluateFrame,
	const TCHAR* Context)
{
	USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();

	// The first frame warms up whatever the route builds on its first evaluation
	EvaluateFrame(FirstFrame - 1);

	for (int32 Frame = FirstFrame; Frame < FirstFrame + NumFrames; ++Frame)
	{
		const TArray<FTransform> Pose = EvaluateFrame(Frame);
		const FString FrameContext = FString::Printf(TEXT("%s, frame %d"), Context, Frame);

		if (!PoseDiffersFromReferencePose(Component, Pose))
		{
			Test.AddError(FString::Printf(TEXT("%s: the mesh is still in its reference pose (its own animation is %ls)."),
				*FrameContext, Component->bEnableAnimation ? TEXT("on") : TEXT("off")));
			return;
		}

		const double Time = static_cast<double>(Frame) / FMixerSequenceFixture::DisplayRate;
		if (!PosesMatch(Test, Pose, SampleAnimation(Anim, Component, Time), FrameContext))
		{
			return;
		}
	}
}

/** Adds the sequence's only contribution: one animation at full weight that the actor does not play by itself. */
static UAnimSequence* AddSequenceAnimation(FMixerSequenceFixture& Fixture)
{
	UAnimSequence* Anim = MakeTestAnimSequence(Fixture.GetSkeleton(), 3.0f, 0, false, false);
	return Anim && Fixture.AddAnimationLayer(Anim, 0, 1.0f) ? Anim : nullptr;
}

static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeSequencePlayerDesc(UAnimSequence* Anim)
{
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
	Desc.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
	UE::UAF::FUAFSequencePlayerNodeDesc& Player = Desc.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
	Player.Sequence = Anim;
	Player.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
	return Desc;
}

/**
 * Builds a system that runs one node tree before physics and writes it as the system's output.
 *
 * The tree is made from the system, so a description can bind to variables added to it first.
 */
static UUAFSystem* MakeSystem(
	TFunctionRef<void(UUAFSystem*)> AddVariables,
	TFunctionRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>(UUAFSystem*)> MakeTree,
	FString& OutError)
{
	UFactory* Factory = NewObject<UUAFSystemFactory>(GetTransientPackage());
	UUAFSystem* System = Cast<UUAFSystem>(Factory->FactoryCreateNew(
		UUAFSystem::StaticClass(), CreatePackage(nullptr), TEXT("MixerPawnTargetSystem"), RF_Public | RF_Standalone | RF_Transient, nullptr, GWarn));
	UUAFSystem_EditorData* EditorData = System ? Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System)) : nullptr;
	IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
	URigVMController* Controller = ClientHost ? ClientHost->GetControllerByName(TEXT("RigVMGraph")) : nullptr;
	if (!Controller)
	{
		OutError = TEXT("A UAF system could not be created.");
		return nullptr;
	}

	AddVariables(System);

	URigVMUnitNode* RunNode = Controller->AddUnitNode(FRigUnit_RunAnimNode_v2::StaticStruct(), TEXT("Execute"), FVector2D(200.0, 0.0));
	URigVMUnitNode* WriteNode = Controller->AddUnitNode(FRigUnit_UAFWriteSystemOutput::StaticStruct(), TEXT("Execute"), FVector2D(600.0, 0.0));
	if (!RunNode || !WriteNode)
	{
		OutError = TEXT("The system's nodes could not be added.");
		return nullptr;
	}

	UE::UAF::FUAFAnimNodeDescEx Tree;
	Tree.SetBase(MakeTree(System));
	FString TreeText;
	UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(TreeText, &Tree, nullptr, nullptr, PPF_None, nullptr);

	const FString Run = RunNode->GetName();
	const FString Write = WriteNode->GetName();
	if (!Controller->SetPinDefaultValue(Run + TEXT(".AnimNode"), TreeText, true, false, false, false)
		|| !Controller->AddLink(TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), Run + TEXT(".ExecuteContext"), false)
		|| !Controller->AddLink(Run + TEXT(".ExecuteContext"), Write + TEXT(".ExecuteContext"), false)
		|| !Controller->AddLink(Run + TEXT(".Result"), Write + TEXT(".Value"), false))
	{
		OutError = TEXT("The system's graph could not be wired.");
		return nullptr;
	}

	ClientHost->RecompileVM();
	return System;
}

/** Gives the fixture's actor a UAF component running a system, so the actor's animation comes from UAF. */
static UUAFComponent* AddUAFComponent(FMixerSequenceFixture& Fixture, const UUAFSystem* System)
{
	// UAF only writes to a mesh whose own animation is off, as a UAF actor's always is. A registered
	// mesh defers the change to the end of the frame, which never comes inside a test.
	USkeletalMeshComponent* Mesh = Fixture.Actor->GetSkeletalMeshComponent();
	Mesh->UnregisterComponent();
	Mesh->SetEnableAnimation(false);
	Mesh->RegisterComponent();

	UUAFComponent* Component = NewObject<UUAFComponent>(Fixture.Actor);
	Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System));
	Fixture.Actor->AddInstanceComponent(Component);
	Component->RegisterComponent();
	return Component->GetSystemReference().IsValid() ? Component : nullptr;
}

/** Builds an Anim Blueprint whose graph is a single Sequencer mixer target node feeding the output pose. */
static UAnimBlueprint* MakeMixerTargetAnimBlueprint(USkeleton* Skeleton, FName TargetName, FString& OutError)
{
	UAnimBlueprint* AnimBlueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UAnimInstance::StaticClass(), CreatePackage(nullptr), TEXT("MixerPawnTargetAnimBlueprint"), BPTYPE_Normal,
		UAnimBlueprint::StaticClass(), UAnimBlueprintGeneratedClass::StaticClass()));
	if (!AnimBlueprint)
	{
		OutError = TEXT("An Anim Blueprint could not be created.");
		return nullptr;
	}
	AnimBlueprint->TargetSkeleton = Skeleton;

	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : AnimBlueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetSchema() && Graph->GetSchema()->IsA<UAnimationGraphSchema>())
		{
			AnimGraph = Graph;
			break;
		}
	}

	UAnimGraphNode_Root* Root = nullptr;
	if (AnimGraph)
	{
		for (UEdGraphNode* Node : AnimGraph->Nodes)
		{
			Root = Root ? Root : Cast<UAnimGraphNode_Root>(Node);
		}
	}
	if (!Root)
	{
		OutError = TEXT("The Anim Blueprint has no anim graph output.");
		return nullptr;
	}

	FGraphNodeCreator<UAnimGraphNode_SequencerMixerTarget> Creator(*AnimGraph);
	UAnimGraphNode_SequencerMixerTarget* TargetNode = Creator.CreateNode();
	TargetNode->Node.TargetName = TargetName;
	Creator.Finalize();

	UEdGraphPin* PoseOut = TargetNode->FindPin(TEXT("Pose"), EGPD_Output);
	UEdGraphPin* ResultIn = Root->FindPin(TEXT("Result"), EGPD_Input);
	if (!PoseOut || !ResultIn || !AnimGraph->GetSchema()->TryCreateConnection(PoseOut, ResultIn))
	{
		OutError = TEXT("The mixer target node could not be connected to the output pose.");
		return nullptr;
	}

	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
	if (AnimBlueprint->Status == BS_Error || !AnimBlueprint->GeneratedClass)
	{
		OutError = TEXT("The Anim Blueprint failed to compile.");
		return nullptr;
	}
	return AnimBlueprint;
}

} // namespace UE::MovieScene::Tests::PawnTarget

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerPawnTarget_AnimBlueprint,
	"MovieScene.AnimMixer.PawnTarget.AnimBlueprint",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerPawnTarget_AnimBlueprint::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::PawnTarget;

	USkeleton* Skeleton = LoadTestSkeleton();
	if (!Skeleton)
	{
		AddError(TEXT("No engine skeletal mesh with a skeleton was available."));
		return false;
	}

	const FName TargetName(TEXT("PawnTargetTest"));
	FString Error;
	const TStrongObjectPtr<UAnimBlueprint> AnimBlueprint(MakeMixerTargetAnimBlueprint(Skeleton, TargetName, Error));
	if (!AnimBlueprint)
	{
		AddError(Error);
		return false;
	}

	for (const bool bUseAnimOps : { false, true })
	{
		const FScopedBackend Backend(bUseAnimOps);

		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		USkeletalMeshComponent* Mesh = Fixture.Actor->GetSkeletalMeshComponent();
		Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Mesh->SetAnimInstanceClass(AnimBlueprint->GeneratedClass);
		if (!Mesh->GetAnimInstance())
		{
			AddError(TEXT("The mesh did not create an instance of the Anim Blueprint."));
			return false;
		}

		Fixture.MixerTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimBlueprintTarget>::Make(TargetName);
		UAnimSequence* Anim = AddSequenceAnimation(Fixture);
		if (!Anim || !Fixture.StartPlayer())
		{
			AddError(Anim ? Fixture.FailureReason : TEXT("The sequence's animation could not be added."));
			return false;
		}

		ExpectPlaysSequence(*this, Fixture, Anim,
			[&Fixture, bUseAnimOps](int32 Frame) { return Fixture.EvaluateAndReadMeshPose(bUseAnimOps, Frame); },
			bUseAnimOps ? TEXT("Anim Blueprint, anim node backend") : TEXT("Anim Blueprint, task backend"));

		Fixture.Teardown();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerPawnTarget_UAFLayer,
	"MovieScene.AnimMixer.PawnTarget.UAFLayer",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerPawnTarget_UAFLayer::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::PawnTarget;

	const FScopedBackend Backend(true);

	USkeleton* Skeleton = LoadTestSkeleton();
	if (!Skeleton)
	{
		AddError(TEXT("No engine skeletal mesh with a skeleton was available."));
		return false;
	}

	// The actor plays an animation of its own until a request arrives
	const TStrongObjectPtr<UAnimSequence> OwnAnim(MakeTestAnimSequence(Skeleton, 3.0f, 3, false, false));
	const FName RequestName(TEXT("MixerRequest"));

	FString Error;
	const TStrongObjectPtr<UUAFSystem> System(MakeSystem(
		[&RequestName](UUAFSystem* InSystem)
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InSystem);
			UAnimNextVariableEntry* Entry = EditorData->AddVariable(
				RequestName, FAnimNextParamType::GetType<UE::UAF::FUAFOverrideAssetRequest>(), FString(), false, false);
			if (IUAFRigVMVariableInterface* Variable = Entry)
			{
				Variable->SetVariableScope(EUAFVariableScope::Input, false);
			}
		},
		[&OwnAnim, &RequestName](UUAFSystem* InSystem)
		{
			TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
			Desc.InitializeAs<UE::UAF::FUAFOverrideAssetSlotNodeDesc>();
			UE::UAF::FUAFOverrideAssetSlotNodeDesc& Slot = Desc.GetMutable<UE::UAF::FUAFOverrideAssetSlotNodeDesc>();
			Slot.Fallback.SetBase(MakeSequencePlayerDesc(OwnAnim.Get()));

			FUAFPropertyBinding Binding;
			Binding.SourceType = EUAFBindingSourceType::Variable;
			Binding.SourceVariable = FAnimNextVariableReference::FromName(RequestName, InSystem);
			Slot.Request.SetBinding(MoveTemp(Binding));
			return Desc;
		},
		Error));

	if (!System || !System->GetInputVariableDefaults().FindPropertyDescByName(RequestName))
	{
		AddError(System ? TEXT("The system has no input variable for the layer request.") : Error);
		return false;
	}

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	if (!AddUAFComponent(Fixture, System.Get()))
	{
		AddError(TEXT("The UAF component did not start its system."));
		return false;
	}

	FMovieSceneAnimNextInjectionTarget Target;
	Target.Route = EMovieSceneAnimMixerUAFRoute::Layer;
	Target.LayerRequest = RequestName;
	Fixture.MixerTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimNextInjectionTarget>::Make(Target);

	UAnimSequence* Anim = AddSequenceAnimation(Fixture);
	if (!Anim || !Fixture.StartPlayer())
	{
		AddError(Anim ? Fixture.FailureReason : TEXT("The sequence's animation could not be added."));
		return false;
	}

	ExpectPlaysSequence(*this, Fixture, Anim,
		[&Fixture](int32 Frame) { return EvaluateAndTickWorld(Fixture, Frame); },
		TEXT("UAF layer"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerPawnTarget_UAFTakeover,
	"MovieScene.AnimMixer.PawnTarget.UAFTakeover",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerPawnTarget_UAFTakeover::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::PawnTarget;

	const FScopedBackend Backend(true);

	USkeleton* Skeleton = LoadTestSkeleton();
	if (!Skeleton)
	{
		AddError(TEXT("No engine skeletal mesh with a skeleton was available."));
		return false;
	}

	// The system only writes its own animation: no layer to hand the mixer to and no site to inject into
	const TStrongObjectPtr<UAnimSequence> OwnAnim(MakeTestAnimSequence(Skeleton, 3.0f, 3, false, false));

	FString Error;
	const TStrongObjectPtr<UUAFSystem> System(MakeSystem(
		[](UUAFSystem*) {},
		[&OwnAnim](UUAFSystem*) { return MakeSequencePlayerDesc(OwnAnim.Get()); },
		Error));
	if (!System)
	{
		AddError(Error);
		return false;
	}

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	if (!AddUAFComponent(Fixture, System.Get()))
	{
		AddError(TEXT("The UAF component did not start its system."));
		return false;
	}

	FMovieSceneAnimNextInjectionTarget Target;
	Target.Route = EMovieSceneAnimMixerUAFRoute::Takeover;
	Target.TakeoverPhase = TG_PrePhysics;
	Fixture.MixerTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimNextInjectionTarget>::Make(Target);

	UAnimSequence* Anim = AddSequenceAnimation(Fixture);
	if (!Anim || !Fixture.StartPlayer())
	{
		AddError(Anim ? Fixture.FailureReason : TEXT("The sequence's animation could not be added."));
		return false;
	}

	ExpectPlaysSequence(*this, Fixture, Anim,
		[&Fixture](int32 Frame) { return EvaluateAndTickWorld(Fixture, Frame); },
		TEXT("UAF takeover"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerPawnTarget_UAFLegacyInjection,
	"MovieScene.AnimMixer.PawnTarget.UAFLegacyInjection",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerPawnTarget_UAFLegacyInjection::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::PawnTarget;

	// Off is the default, and with it every UAF target injects
	const FScopedBackend Backend(false);

	// The module the mixer gives an actor with no system of its own runs an anim graph at an injection site
	const UUAFSystem* System = GetDefault<UMovieSceneAnimMixerSettings>()->DefaultUAFModule.LoadSynchronous();
	if (!System)
	{
		AddError(TEXT("The mixer's default UAF module could not be loaded."));
		return false;
	}

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	if (!AddUAFComponent(Fixture, System))
	{
		AddError(TEXT("The UAF component did not start its system."));
		return false;
	}

	Fixture.MixerTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimNextInjectionTarget>::Make();

	UAnimSequence* Anim = AddSequenceAnimation(Fixture);
	if (!Anim || !Fixture.StartPlayer())
	{
		AddError(Anim ? Fixture.FailureReason : TEXT("The sequence's animation could not be added."));
		return false;
	}

	ExpectPlaysSequence(*this, Fixture, Anim,
		[&Fixture](int32 Frame) { return EvaluateAndTickWorld(Fixture, Frame); },
		TEXT("UAF legacy injection"));

	Fixture.Teardown();
	return true;
}

/**
 * Root motion goes to the actor while a transform track also moves it, and the playhead crosses a gap between two
 * animation sections. For every way an actor runs its own anim graph or UAF system, and on both backends where the
 * route can take either, the actor must follow its transform track in the gap.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerPawnTarget_RootMotionGap,
	"MovieScene.AnimMixer.PawnTarget.RootMotionGapFollowsTransformTrack",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerPawnTarget_RootMotionGap::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::PawnTarget;

	USkeleton* Skeleton = LoadTestSkeleton();
	if (!Skeleton)
	{
		AddError(TEXT("No engine skeletal mesh with a skeleton was available."));
		return false;
	}

	// Everything compiled is built before any fixture, since compiling can collect garbage.
	const FName AnimBlueprintTargetName(TEXT("PawnTargetGapTest"));
	const TStrongObjectPtr<UAnimSequence> OwnAnim(MakeTestAnimSequence(Skeleton, 3.0f, 3, false, false));
	const FName RequestName(TEXT("MixerRequest"));

	FString Error;
	const TStrongObjectPtr<UAnimBlueprint> AnimBlueprint(MakeMixerTargetAnimBlueprint(Skeleton, AnimBlueprintTargetName, Error));
	const TStrongObjectPtr<UUAFSystem> LayerSystem(MakeSystem(
		[&RequestName](UUAFSystem* InSystem)
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InSystem);
			UAnimNextVariableEntry* Entry = EditorData->AddVariable(
				RequestName, FAnimNextParamType::GetType<UE::UAF::FUAFOverrideAssetRequest>(), FString(), false, false);
			if (IUAFRigVMVariableInterface* Variable = Entry)
			{
				Variable->SetVariableScope(EUAFVariableScope::Input, false);
			}
		},
		[&OwnAnim, &RequestName](UUAFSystem* InSystem)
		{
			TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
			Desc.InitializeAs<UE::UAF::FUAFOverrideAssetSlotNodeDesc>();
			UE::UAF::FUAFOverrideAssetSlotNodeDesc& Slot = Desc.GetMutable<UE::UAF::FUAFOverrideAssetSlotNodeDesc>();
			Slot.Fallback.SetBase(MakeSequencePlayerDesc(OwnAnim.Get()));

			FUAFPropertyBinding Binding;
			Binding.SourceType = EUAFBindingSourceType::Variable;
			Binding.SourceVariable = FAnimNextVariableReference::FromName(RequestName, InSystem);
			Slot.Request.SetBinding(MoveTemp(Binding));
			return Desc;
		},
		Error));
	const TStrongObjectPtr<UUAFSystem> TakeoverSystem(MakeSystem(
		[](UUAFSystem*) {},
		[&OwnAnim](UUAFSystem*) { return MakeSequencePlayerDesc(OwnAnim.Get()); },
		Error));
	const UUAFSystem* InjectionSystem = GetDefault<UMovieSceneAnimMixerSettings>()->DefaultUAFModule.LoadSynchronous();
	if (!AnimBlueprint || !LayerSystem || !TakeoverSystem || !InjectionSystem)
	{
		AddError(Error.IsEmpty() ? TEXT("The mixer's default UAF module could not be loaded.") : Error);
		return false;
	}

	enum class EActor
	{
		AnimBlueprint,
		UAFLayer,
		UAFTakeover,
		UAFInjection,
	};
	struct FCase
	{
		const TCHAR* Name;
		EActor Actor;
		bool bUseAnimOps;
	};
	const FCase Cases[] =
	{
		{ TEXT("Anim Blueprint, task backend"), EActor::AnimBlueprint, false },
		{ TEXT("Anim Blueprint, anim node backend"), EActor::AnimBlueprint, true },
		{ TEXT("UAF layer"), EActor::UAFLayer, true },
		{ TEXT("UAF takeover"), EActor::UAFTakeover, true },
		{ TEXT("UAF legacy injection"), EActor::UAFInjection, false },
	};

	// One second of animation, a one second gap, then one more second, at the fixture's display rate.
	constexpr int32 FramesPerSecond = FMixerSequenceFixture::DisplayRate;
	constexpr int32 TicksPerSecond = FMixerSequenceFixture::TickResolution;
	constexpr int32 EndFrame = FramesPerSecond * 3;
	constexpr double TrackTravelY = 300.0;

	for (const FCase& Case : Cases)
	{
		for (const EMovieSceneRootMotionGapBehavior GapBehavior : { EMovieSceneRootMotionGapBehavior::ResetToOrigin, EMovieSceneRootMotionGapBehavior::PersistPreviousTransform })
		{
			const FString CaseName = FString::Printf(TEXT("%s, %s"), Case.Name,
				GapBehavior == EMovieSceneRootMotionGapBehavior::ResetToOrigin ? TEXT("reset to origin") : TEXT("persist previous transform"));
			const FScopedBackend Backend(Case.bUseAnimOps);

			FMixerSequenceFixture Fixture;
			if (!Fixture.Setup())
			{
				AddError(Fixture.FailureReason);
				return false;
			}

			// Starting a UAF system can collect garbage, and the fixture's sequence and player are transient and
			// otherwise unreferenced, so they are held for the whole case.
			const TStrongObjectPtr<ULevelSequence> KeepSequence(Fixture.Sequence);
			TStrongObjectPtr<ULevelSequencePlayer> KeepPlayer;

			switch (Case.Actor)
			{
			case EActor::AnimBlueprint:
			{
				USkeletalMeshComponent* Mesh = Fixture.Actor->GetSkeletalMeshComponent();
				Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
				Mesh->SetAnimInstanceClass(AnimBlueprint->GeneratedClass);
				Fixture.MixerTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimBlueprintTarget>::Make(AnimBlueprintTargetName);
				break;
			}
			case EActor::UAFLayer:
			case EActor::UAFTakeover:
			case EActor::UAFInjection:
			{
				const UUAFSystem* System = Case.Actor == EActor::UAFLayer ? LayerSystem.Get()
					: Case.Actor == EActor::UAFTakeover ? TakeoverSystem.Get()
					: InjectionSystem;
				if (!AddUAFComponent(Fixture, System))
				{
					AddError(FString::Printf(TEXT("%s: the UAF component did not start its system."), *CaseName));
					continue;
				}
				FMovieSceneAnimNextInjectionTarget Target;
				if (Case.Actor == EActor::UAFLayer)
				{
					Target.Route = EMovieSceneAnimMixerUAFRoute::Layer;
					Target.LayerRequest = RequestName;
				}
				else if (Case.Actor == EActor::UAFTakeover)
				{
					Target.Route = EMovieSceneAnimMixerUAFRoute::Takeover;
					Target.TakeoverPhase = TG_PrePhysics;
				}
				Fixture.MixerTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimNextInjectionTarget>::Make(Target);
				break;
			}
			}

			// Sections whose animation has root motion get root motion settings, which bring the root motion target onto
			// the track with its own root motion section. That section decides where the root motion goes.
			UAnimSequence* Anim = MakeTestAnimSequence(Fixture.GetSkeleton(), 1.0f, 0);
			if (!Anim
				|| !Fixture.AddAnimationSpan(Anim, 0, 1.0f, 0, TicksPerSecond)
				|| !Fixture.AddAnimationSpan(Anim, 0, 1.0f, TicksPerSecond * 2, TicksPerSecond * 3))
			{
				AddError(FString::Printf(TEXT("%s: the sections could not be added."), *CaseName));
				Fixture.Teardown();
				continue;
			}
			UMovieSceneRootMotionTargetDecoration* RootMotionTarget = Fixture.MixerTrack->FindDecoration<UMovieSceneRootMotionTargetDecoration>();
			UMovieSceneRootMotionSection* RootMotionSection = RootMotionTarget ? RootMotionTarget->GetRootMotionSection() : nullptr;
			TArrayView<FMovieSceneByteChannel*> DestinationChannels = RootMotionSection
				? RootMotionSection->GetChannelProxy().GetChannels<FMovieSceneByteChannel>()
				: TArrayView<FMovieSceneByteChannel*>();
			if (!TestTrue(FString::Printf(TEXT("%s: the track has a root motion target"), *CaseName), RootMotionSection && DestinationChannels.Num() > 0)
				|| !RootMotionSection)
			{
				Fixture.Teardown();
				continue;
			}
			DestinationChannels[0]->SetDefault(static_cast<uint8>(EMovieSceneRootMotionDestination::Actor));
			RootMotionSection->GapBehavior = GapBehavior;

			UMovieScene3DTransformTrack* TransformTrack = Fixture.MovieScene->AddTrack<UMovieScene3DTransformTrack>(Fixture.Binding);
			UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
			TransformSection->SetRange(TRange<FFrameNumber>::All());
			TransformTrack->AddSection(*TransformSection);
			FMovieSceneDoubleChannel* LocationY = TransformSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(1);
			LocationY->AddLinearKey(FFrameNumber(0), 0.0);
			LocationY->AddLinearKey(FFrameNumber(TicksPerSecond * 3), TrackTravelY);

			if (!Fixture.StartPlayer())
			{
				AddError(FString::Printf(TEXT("%s: %s"), *CaseName, *Fixture.FailureReason));
				Fixture.Teardown();
				continue;
			}
			KeepPlayer.Reset(Fixture.Player);

			// A UAF actor applies the result when the world ticks; the others when the mesh updates its animation.
			auto EvaluateFrame = [&Fixture, &Case](int32 Frame)
			{
				if (Case.Actor == EActor::AnimBlueprint)
				{
					return Fixture.EvaluateAndReadActorTransform(Case.bUseAnimOps, Frame).GetTranslation();
				}
				EvaluateAndTickWorld(Fixture, Frame);
				return Fixture.Actor->GetActorLocation();
			};
			auto TrackY = [](int32 Frame)
			{
				return TrackTravelY * static_cast<double>(Frame) / static_cast<double>(EndFrame);
			};

			// The first frames warm up whatever the route builds on its first evaluations.
			EvaluateFrame(0);
			const FVector Start = EvaluateFrame(1);
			const FVector InFirstSection = EvaluateFrame(FramesPerSecond / 2);
			const FVector MovedByRootMotion = InFirstSection - Start - FVector(0.0, TrackY(FramesPerSecond / 2) - TrackY(1), 0.0);
			if (!TestTrue(FString::Printf(TEXT("%s: root motion reaches the actor through this route (moved %s besides the track)"), *CaseName, *MovedByRootMotion.ToString()),
				MovedByRootMotion.Size() > 1.0))
			{
				Fixture.Teardown();
				continue;
			}

			// Moving into the gap and through it.
			for (const int32 Frame : { FramesPerSecond + FramesPerSecond / 4, FramesPerSecond + FramesPerSecond * 3 / 4 })
			{
				const FVector Location = EvaluateFrame(Frame);
				TestTrue(FString::Printf(TEXT("%s: at frame %d in the gap the actor follows the transform track (Y %.2f, expected %.2f)"),
					*CaseName, Frame, Location.Y, TrackY(Frame)),
					FMath::IsNearlyEqual(Location.Y, TrackY(Frame), 0.5));
			}

			Fixture.Teardown();
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
