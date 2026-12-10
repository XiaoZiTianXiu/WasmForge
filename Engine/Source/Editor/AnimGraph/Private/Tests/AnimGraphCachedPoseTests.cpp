// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphNode_IdentityPose.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimNode_SaveCachedPose.h"
#include "Animation/AnimNode_UseCachedPose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Math/Transform.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CString.h"
#include "PreviewScene.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGraph::CachedPoseTests
{
	// A template anim blueprint compiles without a skeleton. CreateBlueprint marks the asset standalone,
	// so release that on scope exit for GC to reclaim it.
	struct FTempAnimBlueprint
	{
		UAnimBlueprint* Blueprint = nullptr;

		explicit FTempAnimBlueprint(const TCHAR* NamePrefix)
		{
			Blueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UAnimInstance::StaticClass(),
				GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), FName(NamePrefix)),
				BPTYPE_Normal,
				UAnimBlueprint::StaticClass(),
				UAnimBlueprintGeneratedClass::StaticClass(),
				NAME_None));

			if (Blueprint)
			{
				Blueprint->bIsTemplate = true;
				Blueprint->TargetSkeleton = nullptr;
			}
		}

		~FTempAnimBlueprint()
		{
			if (Blueprint)
			{
				Blueprint->ClearFlags(RF_Standalone);
			}
		}
	};

	static UEdGraph* FindAnimGraph(const UAnimBlueprint& Blueprint)
	{
		for (UEdGraph* Graph : Blueprint.FunctionGraphs)
		{
			if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
			{
				return Graph;
			}
		}
		return nullptr;
	}

	template<typename NodeType>
	static NodeType* SpawnNode(UEdGraph& Graph)
	{
		FGraphNodeCreator<NodeType> NodeCreator(Graph);
		NodeType* Node = NodeCreator.CreateNode();
		NodeCreator.Finalize();
		return Node;
	}

	static bool ConnectPose(UEdGraphNode& OutputNode, UEdGraphNode& InputNode, const FName InputPinName)
	{
		static const FName OutputPinName(TEXT("Pose"));

		UEdGraphPin* OutputPin = OutputNode.FindPin(OutputPinName, EGPD_Output);
		UEdGraphPin* InputPin = InputNode.FindPin(InputPinName, EGPD_Input);
		return OutputPin && InputPin && OutputNode.GetSchema()->TryCreateConnection(OutputPin, InputPin);
	}

	// Walks the pose links baked into the generated class CDO, i.e. the graph FPoseLink::Evaluate will follow at runtime.
	class FCompiledPoseGraph
	{
	public:
		explicit FCompiledPoseGraph(UAnimBlueprintGeneratedClass& InClass)
			: Class(InClass)
			, DefaultObject(InClass.GetDefaultObject())
		{
		}

		// The node property a pose link on InNode resolves to, by its struct type and the graph node it was compiled from
		template<typename NodeType>
		const FStructProperty* GetPropertyForNode(const UAnimGraphNode_Base* InNode)
		{
			return Class.GetPropertyForNode<NodeType>(InNode);
		}

		// Property names along the first cycle found, in traversal order; empty when the graph is acyclic
		TArray<FString> FindCycle() const
		{
			const int32 NumNodes = Class.GetAnimNodeProperties().Num();

			TArray<EVisitState> States;
			States.Init(EVisitState::Unvisited, NumNodes);

			TArray<int32> Path;
			for (int32 StartIndex = 0; StartIndex < NumNodes; ++StartIndex)
			{
				if (States[StartIndex] == EVisitState::Unvisited && Visit(StartIndex, States, Path))
				{
					TArray<FString> CycleNames;
					for (const int32 NodeIndex : Path)
					{
						CycleNames.Add(Class.GetAnimNodeProperties()[NodeIndex]->GetName());
					}
					return CycleNames;
				}
			}
			return {};
		}

	private:
		enum class EVisitState : uint8
		{
			Unvisited,
			InProgress,
			Done,
		};

		void AppendLinkedNodeIndices(int32 NodeIndex, TArray<int32>& OutLinkedIndices) const
		{
			const FStructProperty* NodeProperty = Class.GetAnimNodeProperties()[NodeIndex];
			const void* NodeData = NodeProperty->ContainerPtrToValuePtr<void>(DefaultObject);

			for (TFieldIterator<FProperty> It(NodeProperty->Struct); It; ++It)
			{
				if (const FStructProperty* LinkProperty = CastField<FStructProperty>(*It))
				{
					if (LinkProperty->Struct->IsChildOf(FPoseLinkBase::StaticStruct()))
					{
						AppendLink(*LinkProperty->ContainerPtrToValuePtr<FPoseLinkBase>(NodeData), OutLinkedIndices);
					}
				}
				else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(*It))
				{
					const FStructProperty* InnerProperty = CastField<FStructProperty>(ArrayProperty->Inner);
					if (InnerProperty && InnerProperty->Struct->IsChildOf(FPoseLinkBase::StaticStruct()))
					{
						FScriptArrayHelper ArrayHelper(ArrayProperty, ArrayProperty->ContainerPtrToValuePtr<void>(NodeData));
						for (int32 ElementIndex = 0; ElementIndex < ArrayHelper.Num(); ++ElementIndex)
						{
							AppendLink(*reinterpret_cast<const FPoseLinkBase*>(ArrayHelper.GetRawPtr(ElementIndex)), OutLinkedIndices);
						}
					}
				}
			}
		}

		void AppendLink(const FPoseLinkBase& Link, TArray<int32>& OutLinkedIndices) const
		{
			if (Class.GetAnimNodeProperties().IsValidIndex(Link.LinkID))
			{
				OutLinkedIndices.Add(Link.LinkID);
			}
		}

		bool Visit(int32 NodeIndex, TArray<EVisitState>& States, TArray<int32>& Path) const
		{
			States[NodeIndex] = EVisitState::InProgress;
			Path.Push(NodeIndex);

			TArray<int32> LinkedIndices;
			AppendLinkedNodeIndices(NodeIndex, LinkedIndices);
			for (const int32 LinkedIndex : LinkedIndices)
			{
				if (States[LinkedIndex] == EVisitState::InProgress)
				{
					Path.Push(LinkedIndex);
					return true;
				}
				if (States[LinkedIndex] == EVisitState::Unvisited && Visit(LinkedIndex, States, Path))
				{
					return true;
				}
			}

			Path.Pop();
			States[NodeIndex] = EVisitState::Done;
			return false;
		}

		UAnimBlueprintGeneratedClass& Class;
		UObject* DefaultObject;
	};

	// Root <- Use(Owner) ; Owner <- Use(Leaf) ; Leaf <- IdentityPose
	struct FCachedPoseChain
	{
		UAnimGraphNode_SaveCachedPose* LeafSave = nullptr;
		UAnimGraphNode_SaveCachedPose* OwnerSave = nullptr;
		UAnimGraphNode_UseCachedPose* InnerUse = nullptr;
		UAnimGraphNode_UseCachedPose* OuterUse = nullptr;

		bool Build(UEdGraph& Graph, const FString& LeafCacheName, const FString& OwnerCacheName)
		{
			static const FName PosePinName(TEXT("Pose"));
			static const FName ResultPinName(TEXT("Result"));

			TArray<UAnimGraphNode_Root*> RootNodes;
			Graph.GetNodesOfClass(RootNodes);
			if (RootNodes.Num() != 1)
			{
				return false;
			}

			UAnimGraphNode_IdentityPose* LeafPose = SpawnNode<UAnimGraphNode_IdentityPose>(Graph);

			LeafSave = SpawnNode<UAnimGraphNode_SaveCachedPose>(Graph);
			LeafSave->CacheName = LeafCacheName;

			OwnerSave = SpawnNode<UAnimGraphNode_SaveCachedPose>(Graph);
			OwnerSave->CacheName = OwnerCacheName;

			InnerUse = SpawnNode<UAnimGraphNode_UseCachedPose>(Graph);
			InnerUse->SaveCachedPoseNode = LeafSave;

			OuterUse = SpawnNode<UAnimGraphNode_UseCachedPose>(Graph);
			OuterUse->SaveCachedPoseNode = OwnerSave;

			return ConnectPose(*LeafPose, *LeafSave, PosePinName)
				&& ConnectPose(*InnerUse, *OwnerSave, PosePinName)
				&& ConnectPose(*OuterUse, *RootNodes[0], ResultPinName);
		}
	};

}

// Drives a circular cached pose graph through a real update and evaluation. The Save Cached Pose node has to break
// the recursion itself: the pose link check that reports it in editor builds is compiled out of shipping. The cycle
// is written into the class defaults by hand, the way an asset compiled with two Save Cached Pose nodes sharing a
// cache name carries it, so the test does not depend on how the compiler resolves that name.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGraphCachedPoseCircularLinkEvaluationTest, "Animation.AnimGraph.CachedPose.CircularLinkEvaluatesWithoutRecursing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimGraphCachedPoseCircularLinkEvaluationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGraph::CachedPoseTests;

	USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
	if (!TestNotNull(TEXT("Engine tutorial skeletal mesh loaded"), SkeletalMesh))
	{
		return false;
	}

	FTempAnimBlueprint TempBlueprint(TEXT("CachedPoseCircularEvaluation"));
	UAnimBlueprint* Blueprint = TempBlueprint.Blueprint;
	if (!TestNotNull(TEXT("Anim blueprint created"), Blueprint))
	{
		return false;
	}
	Blueprint->bIsTemplate = false;
	Blueprint->TargetSkeleton = SkeletalMesh->GetSkeleton();

	UEdGraph* AnimGraph = FindAnimGraph(*Blueprint);
	if (!TestNotNull(TEXT("Anim graph exists"), AnimGraph))
	{
		return false;
	}

	FCachedPoseChain Chain;
	if (!TestTrue(TEXT("Cached pose chain built"), Chain.Build(*AnimGraph, TEXT("LeafPose"), TEXT("OwnerPose"))))
	{
		return false;
	}

	FCompilerResultsLog Log;
	Log.bSilentMode = true;
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &Log);
	if (!TestEqual(TEXT("Anim blueprint compiled without errors"), Log.NumErrors, 0))
	{
		return false;
	}

	UAnimBlueprintGeneratedClass* GeneratedClass = Cast<UAnimBlueprintGeneratedClass>(Blueprint->GeneratedClass);
	if (!TestNotNull(TEXT("Generated class"), GeneratedClass))
	{
		return false;
	}

	// Point the inner Use Cached Pose back at the Save Cached Pose node that owns it. Instances copy their links from
	// the class defaults, so this has to happen before the component creates its anim instance.
	FCompiledPoseGraph CompiledGraph(*GeneratedClass);
	UObject* DefaultObject = GeneratedClass->GetDefaultObject();
	const FStructProperty* OwnerSaveProperty = CompiledGraph.GetPropertyForNode<FAnimNode_SaveCachedPose>(Chain.OwnerSave);
	FAnimNode_UseCachedPose* InnerNode = GeneratedClass->GetPropertyInstance<FAnimNode_UseCachedPose>(DefaultObject, Chain.InnerUse);
	if (!TestNotNull(TEXT("Owner Save Cached Pose compiled"), OwnerSaveProperty) || !TestNotNull(TEXT("Inner Use Cached Pose compiled"), InnerNode))
	{
		return false;
	}

	InnerNode->LinkToCachingNode.LinkID = GeneratedClass->GetAnimNodeProperties().IndexOfByKey(OwnerSaveProperty);
	if (!TestFalse(TEXT("Class defaults hold a circular cached pose link"), CompiledGraph.FindCycle().IsEmpty()))
	{
		return false;
	}

	// The guards report through ensureMsgf. The handled-ensure report is a heading, an empty line and the
	// message plus callstack, all at Error verbosity, so silence each of those shapes for this test only.
	// Under -CrashForUAT -stdout (Gauntlet) the report is also wrapped in begin/end stack markers.
	AddExpectedError(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT(""), EAutomationExpectedErrorFlags::Exact, -1);
	AddExpectedError(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("Circular cached pose 'OwnerPose'"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("stack for UAT"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedMessage(TEXT("Script Stack"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	int32 NumCircularPoseEnsures = 0;
	const FDelegateHandle EnsureHandle = FCoreDelegates::OnEnsureFailed.AddLambda(
		[&NumCircularPoseEnsures](const ANSICHAR* Expr, const ANSICHAR* File, int32 Line, const TCHAR* Msg, const TCHAR* CombinedErrorMsg)
		{
			if (FCString::Strstr(Msg, TEXT("Circular cached pose 'OwnerPose'")) != nullptr)
			{
				++NumCircularPoseEnsures;
			}
		});

	FPreviewScene PreviewScene;
	USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	Component->SetSkeletalMesh(SkeletalMesh);
	PreviewScene.AddComponent(Component, FTransform::Identity);
	Component->SetAnimInstanceClass(GeneratedClass);

	// Outside a tick there is no completion handle, so this evaluates synchronously on this thread
	Component->TickAnimation(0.0f, false);
	Component->RefreshBoneTransforms();

	FCoreDelegates::OnEnsureFailed.Remove(EnsureHandle);

	UAnimInstance* AnimInstance = Component->GetAnimInstance();
	TestNotNull(TEXT("Anim instance created"), AnimInstance);
	TestTrue(TEXT("Anim instance uses the compiled class"), AnimInstance && AnimInstance->GetClass() == GeneratedClass);
	TestTrue(TEXT("Save Cached Pose reported the re-entrant update and evaluation"), NumCircularPoseEnsures >= 1);

	PreviewScene.RemoveComponent(Component);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
