// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextTest.h"
#include "AutoRTFM.h"
#include "Component/AnimNextComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/ModuleTaskContext.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/SystemReference.h"
#include "Module/UAFMeshTransformComponent.h"
#include "Module/UAFSystemAssetData.h"
#include "Module/UAFWeakSystemReference.h"
#include "ObjectTools.h"
#include "RigVMCore/RigVMWorldTransformDataSource.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "RigVMModel/RigVMController.h"
#include "StructUtils/PropertyBag.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Tasks/Task.h"
#include "UAFTestBlueprintLibrary.h"
#include "UAFTestsUtilities.h"
#include "UObject/StrongObjectPtr.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableContext.h"

#include <atomic>

namespace UE::UAF::Tests
{

namespace TransformNodeTests
{

const FTransform TestTransformA(FQuat(FVector(0.0, 0.0, 1.0), 0.5), FVector(10.0, 20.0, 30.0), FVector(1.5, 1.5, 1.5));
const FTransform TestTransformB(FQuat(FVector(1.0, 0.0, 0.0), 1.0), FVector(-5.0, 7.0, 100.0), FVector(2.0, 2.0, 2.0));

// Mesh offset from the actor root, as on a character
const FTransform MeshOffset(FQuat(FVector(0.0, 0.0, 1.0), -0.25), FVector(0.0, 0.0, -90.0));

const TCHAR* const MeshVariableName = TEXT("MeshXform");
const TCHAR* const HostVariableName = TEXT("HostXform");
const TCHAR* const PostPhysicsMeshVariableName = TEXT("PostPhysicsMeshXform");
const TCHAR* const UserEventMeshVariableName = TEXT("UserEventMeshXform");
const FName UserEventName = TEXT("ReadMeshTransform");

// A failed read never matches, so an expected identity cannot hide a missing variable
bool TransformsNearlyEqual(const TOptional<FTransform>& InA, const FTransform& InB)
{
	return InA.IsSet() && InA->Equals(InB, UE_KINDA_SMALL_NUMBER);
}

} // namespace TransformNodeTests

// Get Mesh Transform and Get Host Transform on systems hosted by a UUAFComponent or run by their own host
TEST_CLASS(FUAFTransformNodeTests, "Animation.UAF.System")
{
	UUAFSystem* System = nullptr;
	AActor* Actor = nullptr;
	USkeletalMeshComponent* MeshComponent = nullptr;
	UUAFComponent* Component = nullptr;
	UEditorActorSubsystem* EditorActorSubsystem = nullptr;

	struct FResult
	{
		TOptional<FTransform> Mesh;
		TOptional<FTransform> Host;
	};

	// Returns an unset value if the read fails
	static TOptional<FTransform> ReadTransformVariable(const FSystemReference& InSystem, const UUAFSystem* InAsset, const TCHAR* InVariableName)
	{
		FTransform Value = FTransform::Identity;
		const EPropertyBagResult ReadResult = InSystem.DebugReadInternalVariable(FAnimNextVariableReference::FromName(InVariableName, InAsset), FAnimNextParamType::GetType<FTransform>(),
			[&Value](TConstArrayView<uint8> InData)
			{
				Value = *reinterpret_cast<const FTransform*>(InData.GetData());
			});
		if (ReadResult != EPropertyBagResult::Success)
		{
			return TOptional<FTransform>();
		}
		return Value;
	}
	
	BEFORE_EACH()
	{
		EditorActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
		ASSERT_THAT(IsNotNull(EditorActorSubsystem));
	}

	AFTER_EACH()
	{
		if (Component)
		{
			Component->UnregisterComponent();
			Component = nullptr;
		}
		MeshComponent = nullptr;
		if (Actor)
		{
			EditorActorSubsystem->DestroyActor(Actor);
			Actor = nullptr;
		}
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		EditorActorSubsystem = nullptr;
		FUtils::CleanupAfterTests();
	}

	bool AddGetAndSet(URigVMController* InController, const TCHAR* InUnitPath, const TCHAR* InVariableName, const FString& InExecuteSource, FString& OutExecuteSink)
	{
		if (UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<FTransform>(), InVariableName) == nullptr)
		{
			return false;
		}
		URigVMUnitNode* GetNode = InController->AddUnitNodeFromStructPath(InUnitPath, TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		URigVMVariableNode* SetNode = InController->AddVariableNode(InVariableName, TEXT("FTransform"), TBaseStructure<FTransform>::Get(), false, FString(), FVector2D::ZeroVector, FString(), false);
		if (GetNode == nullptr || SetNode == nullptr)
		{
			return false;
		}
		// Callers may pass the same string as source and sink to chain nodes
		const FString ExecuteSink = SetNode->GetName() + TEXT(".ExecuteContext");
		const bool bLinked = InController->AddLink(InExecuteSource, ExecuteSink, false)
			&& InController->AddLink(GetNode->GetName() + TEXT(".Transform"), SetNode->GetName() + TEXT(".Value"), false);
		OutExecuteSink = ExecuteSink;
		return bLinked;
	}

	// Pre-physics writes both nodes into MeshXform and HostXform. Post-physics and a user event each write Get Mesh Transform into their own variable.
	bool CreateSystem()
	{
		using namespace TransformNodeTests;

		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("TransformNodeSystem")));

		IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		URigVMController* Controller = Host->GetControllerByName(TEXT("RigVMGraph"));
		if (Controller == nullptr)
		{
			return false;
		}

		FString Sink;
		if (!AddGetAndSet(Controller, TEXT("/Script/UAF.RigUnit_GetMeshTransform"), MeshVariableName, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), Sink)
			|| !AddGetAndSet(Controller, TEXT("/Script/UAF.RigUnit_GetActorTransform"), HostVariableName, Sink, Sink))
		{
			AddError(TEXT("Could not author the pre-physics nodes"));
			return false;
		}

		URigVMUnitNode* PostPhysicsNode = Controller->AddUnitNode(FRigUnit_AnimNextPostPhysicsEvent::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		if (PostPhysicsNode == nullptr
			|| !AddGetAndSet(Controller, TEXT("/Script/UAF.RigUnit_GetMeshTransform"), PostPhysicsMeshVariableName, PostPhysicsNode->GetName() + TEXT(".ExecuteContext"), Sink))
		{
			AddError(TEXT("Could not author the post-physics nodes"));
			return false;
		}

		URigVMUnitNode* UserEventNode = Controller->AddUnitNode(FRigVMFunction_UserDefinedEvent::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		URigVMPin* EventNamePin = UserEventNode != nullptr ? UserEventNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_UserDefinedEvent, EventName)) : nullptr;
		if (EventNamePin == nullptr
			|| !Controller->SetPinDefaultValue(EventNamePin->GetPinPath(), UserEventName.ToString())
			|| !AddGetAndSet(Controller, TEXT("/Script/UAF.RigUnit_GetMeshTransform"), UserEventMeshVariableName, UserEventNode->GetName() + TEXT(".ExecuteContext"), Sink))
		{
			AddError(TEXT("Could not author the user event nodes"));
			return false;
		}

		Host->RecompileVM();
		const EAnimNextRigVMAssetState State = UUAFRigVMAssetLibrary::GetCompilationState(System);
		if (State != EAnimNextRigVMAssetState::CompiledWithSuccess)
		{
			AddError(FString::Printf(TEXT("System compiled with state %d"), static_cast<int32>(State)));
			return false;
		}
		return true;
	}

	bool AddSystemComponent()
	{
		Component = NewObject<UUAFComponent>(Actor);
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System));
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		return Component->GetSystemReference().IsValid();
	}

	bool SpawnEmptyActor()
	{
		Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
		return Actor != nullptr;
	}

	// The mesh is the actor root, as on a plain skeletal mesh actor
	bool SpawnMeshRootActorWithSystem(const FTransform& InActorTransform)
	{
		if (!SpawnEmptyActor())
		{
			return false;
		}

		MeshComponent = NewObject<USkeletalMeshComponent>(Actor);
		Actor->SetRootComponent(MeshComponent);
		Actor->AddInstanceComponent(MeshComponent);
		MeshComponent->RegisterComponent();
		MeshComponent->SetWorldTransform(InActorTransform);

		return AddSystemComponent();
	}

	// The mesh is offset under a separate root, as on a character
	bool SpawnActorWithSystem(const FTransform& InActorTransform)
	{
		if (!SpawnEmptyActor())
		{
			return false;
		}

		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Actor->AddInstanceComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldTransform(InActorTransform);

		MeshComponent = NewObject<USkeletalMeshComponent>(Actor);
		MeshComponent->SetupAttachment(Root);
		Actor->AddInstanceComponent(MeshComponent);
		MeshComponent->RegisterComponent();
		MeshComponent->SetRelativeTransform(TransformNodeTests::MeshOffset);

		return AddSystemComponent();
	}

	TOptional<FTransform> ReadVariable(const TCHAR* InVariableName) const
	{
		return ReadTransformVariable(Component->SystemReference, System, InVariableName);
	}

	FResult RunEvent(FName InEventName) const
	{
		Component->SystemReference.RunEvent(InEventName, 0.1f);
		return FResult{ ReadVariable(TransformNodeTests::MeshVariableName), ReadVariable(TransformNodeTests::HostVariableName) };
	}

	int32 NumBoundSources() const
	{
		return (Component->MeshTransformSource.Handle.IsValid() ? 1 : 0) + (Component->HostTransformSource.Handle.IsValid() ? 1 : 0);
	}

	FResult RunFrame() const
	{
		return RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
	}

	TEST_METHOD(ReadsMeshAndHostTransforms)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));

		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, MeshOffset * TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformA)));
	}

	TEST_METHOD(FollowsActorMove)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		Actor->SetActorTransform(TestTransformB);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, MeshOffset * TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformB)));
	}

	TEST_METHOD(FollowsMeshMoveWithoutMovingHost)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		const FTransform NewOffset(FVector(5.0, 0.0, -50.0));
		MeshComponent->SetRelativeTransform(NewOffset);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, NewOffset * TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformA)));
	}

	TEST_METHOD(MeshRoot_FollowsActorMove)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnMeshRootActorWithSystem(TestTransformA)));
		RunFrame();

		Actor->SetActorTransform(TestTransformB);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformB)));
	}

	// A move between two events of one frame reaches the second event
	TEST_METHOD(SecondEventSeesMoveBetweenEvents)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		Actor->SetActorTransform(TestTransformB);
		RunEvent(FRigUnit_AnimNextPostPhysicsEvent::DefaultEventName);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadVariable(PostPhysicsMeshVariableName), MeshOffset * TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadVariable(MeshVariableName), MeshOffset * TestTransformA)));
	}

	// User defined events run outside the tick functions and still see the latest transform
	TEST_METHOD(UserEventSeesLatestTransform)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		Actor->SetActorTransform(TestTransformB);
		ASSERT_THAT(IsTrue(Component->SystemReference.RunEventByName_ThreadUnsafe(UserEventName, 0.1f)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadVariable(UserEventMeshVariableName), MeshOffset * TestTransformB)));
	}

	// Control Rig reads world space from this data source
	TEST_METHOD(WorldTransformDataSourceFollowsMesh)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));

		TStrongObjectPtr<URigVMWorldTransformDataSource> DataSource;
		Component->SystemReference.QueueTask([&DataSource](const FModuleTaskContext& InContext)
		{
			InContext.AccessComponent<FUAFMeshTransformComponent>([&DataSource](FUAFMeshTransformComponent& InComponent)
			{
				DataSource.Reset(InComponent.GetWorldTransformDataSource());
			});
		});
		RunFrame();
		ASSERT_THAT(IsTrue(DataSource.IsValid()));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(DataSource->GetWorldTransform(), MeshOffset * TestTransformA)));

		Actor->SetActorTransform(TestTransformB);
		RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(DataSource->GetWorldTransform(), MeshOffset * TestTransformB)));
	}

	TEST_METHOD(MeshRoot_ReRegisterKeepsFollowing)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnMeshRootActorWithSystem(TestTransformA)));
		RunFrame();

		Component->UnregisterComponent();
		ASSERT_THAT(IsFalse(MeshComponent->TransformUpdated.IsBoundToObject(Component)));
		Component->RegisterComponent();
		ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
		const FResult Reseeded = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Reseeded.Mesh, TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Reseeded.Host, TestTransformA)));

		Actor->SetActorTransform(TestTransformB);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformB)));
	}

	TEST_METHOD(ReRegisterKeepsFollowing)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		Component->UnregisterComponent();
		ASSERT_THAT(IsFalse(MeshComponent->TransformUpdated.IsBoundToObject(Component)));
		ASSERT_THAT(IsFalse(Actor->GetRootComponent()->TransformUpdated.IsBoundToObject(Component)));
		Component->RegisterComponent();
		ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
		const FResult Reseeded = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Reseeded.Mesh, MeshOffset * TestTransformA)));

		Actor->SetActorTransform(TestTransformB);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, MeshOffset * TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformB)));
	}

	// Registration cycles and system swaps must not leave extra bindings behind
	TEST_METHOD(RebindingKeepsOneBindingPerSource)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		ASSERT_THAT(AreEqual(2, NumBoundSources()));

		for (int32 Cycle = 0; Cycle < 3; ++Cycle)
		{
			Component->UnregisterComponent();
			Component->RegisterComponent();
			Component->UnregisterSystem();
			Component->RegisterSystem();
		}
		ASSERT_THAT(AreEqual(2, NumBoundSources()));

		// Unbinding removes only the stored handles, so a leaked handle leaves the delegate bound
		Component->UnregisterSystem();
		ASSERT_THAT(IsFalse(MeshComponent->TransformUpdated.IsBoundToObject(Component)));
		ASSERT_THAT(IsFalse(Actor->GetRootComponent()->TransformUpdated.IsBoundToObject(Component)));
	}

	TEST_METHOD(MeshRoot_RebindingKeepsOneBinding)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnMeshRootActorWithSystem(TestTransformA)));
		ASSERT_THAT(AreEqual(1, NumBoundSources()));

		for (int32 Cycle = 0; Cycle < 3; ++Cycle)
		{
			Component->UnregisterComponent();
			Component->RegisterComponent();
			Component->UnregisterSystem();
			Component->RegisterSystem();
		}
		ASSERT_THAT(AreEqual(1, NumBoundSources()));

		Component->UnregisterComponent();
		ASSERT_THAT(IsFalse(MeshComponent->TransformUpdated.IsBoundToObject(Component)));
	}

	// Another binding owned by the same component must survive our unbind and rebind
	TEST_METHOD(ReRegisterKeepsOtherBindings)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnMeshRootActorWithSystem(TestTransformA)));

		int32 ProbeCalls = 0;
		const FDelegateHandle Probe = MeshComponent->TransformUpdated.AddWeakLambda(Component, [&ProbeCalls](USceneComponent*, EUpdateTransformFlags, ETeleportType)
		{
			++ProbeCalls;
		});

		Component->UnregisterComponent();
		Component->RegisterComponent();
		Actor->SetActorTransform(TestTransformB);
		MeshComponent->TransformUpdated.Remove(Probe);
		ASSERT_THAT(IsTrue(ProbeCalls > 0));
	}

	// Sequencer's anim mixer swaps the system of a registered component this way
	TEST_METHOD(SystemSwapReseeds)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		Component->UnregisterSystem();
		Component->RegisterSystem();
		ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
		const FResult Reseeded = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Reseeded.Mesh, MeshOffset * TestTransformA)));

		Actor->SetActorTransform(TestTransformB);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, MeshOffset * TestTransformB)));
	}

	// A recompile rebuilds the instance's components, and the last transforms must survive without a move
	TEST_METHOD(RecompileKeepsTransforms)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System))->RecompileVM();
		ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));

		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, MeshOffset * TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformA)));
	}

	// Get Host Transform must not depend on the actor having a skeletal mesh
	TEST_METHOD(HostWithoutMesh)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnEmptyActor()));
		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Actor->AddInstanceComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldTransform(TestTransformA);
		ASSERT_THAT(IsTrue(AddSystemComponent()));

		const FResult Initial = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Initial.Host, TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Initial.Mesh, FTransform::Identity)));

		Actor->SetActorTransform(TestTransformB);
		const FResult Moved = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Moved.Host, TestTransformB)));
	}

	// With no scene components to read, both nodes report identity
	TEST_METHOD(OwnerWithoutSceneComponents)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnEmptyActor()));
		// Editor spawning adds a default root
		if (USceneComponent* DefaultRoot = Actor->GetRootComponent())
		{
			Actor->SetRootComponent(nullptr);
			DefaultRoot->DestroyComponent();
		}
		ASSERT_THAT(IsTrue(Actor->GetRootComponent() == nullptr));
		ASSERT_THAT(IsTrue(AddSystemComponent()));
		ASSERT_THAT(AreEqual(0, NumBoundSources()));

		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Mesh, FTransform::Identity)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, FTransform::Identity)));
	}

	// Unbinding must not touch a destroyed mesh, and a re-register binds only what remains
	TEST_METHOD(MeshDestroyedBeforeUnregister)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		ASSERT_THAT(IsTrue(SpawnActorWithSystem(TestTransformA)));
		RunFrame();

		MeshComponent->DestroyComponent();
		MeshComponent = nullptr;
		Component->UnregisterComponent();
		ASSERT_THAT(AreEqual(0, NumBoundSources()));

		Component->RegisterComponent();
		ASSERT_THAT(AreEqual(1, NumBoundSources()));
		Actor->SetActorTransform(TestTransformB);
		const FResult Result = RunFrame();
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Result.Host, TestTransformB)));
	}

	// The first ticked frame of a game world sees both transforms, with events dispatched by the tick graph
	TEST_METHOD(GameWorldFirstTickReadsTransforms)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));

		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("UAFTransformNodeTickTest"));
		ASSERT_THAT(IsNotNull(World));
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();

		UUAFComponent* GameComponent = nullptr;
		ON_SCOPE_EXIT
		{
			if (GameComponent)
			{
				GameComponent->UnregisterComponent();
			}
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		};

		AActor* GameActor = World->SpawnActor<AActor>();
		ASSERT_THAT(IsNotNull(GameActor));
		USceneComponent* Root = NewObject<USceneComponent>(GameActor);
		GameActor->SetRootComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldTransform(TestTransformA);
		USkeletalMeshComponent* GameMesh = NewObject<USkeletalMeshComponent>(GameActor);
		GameMesh->SetupAttachment(Root);
		GameMesh->RegisterComponent();
		GameMesh->SetRelativeTransform(MeshOffset);

		GameComponent = NewObject<UUAFComponent>(GameActor);
		GameComponent->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System));
		GameComponent->RegisterComponent();
		static_cast<UActorComponent*>(GameComponent)->Activate();
		ASSERT_THAT(IsTrue(GameComponent->GetSystemReference().IsValid()));

		World->Tick(LEVELTICK_All, 0.016f);

		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(GameComponent->SystemReference, System, MeshVariableName), MeshOffset * TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(GameComponent->SystemReference, System, HostVariableName), TestTransformA)));
	}

	// A host that runs the system itself sets the transforms before each event
	TEST_METHOD(SelfRunningHostSetsTransforms)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), FUtils::GetWorld(), EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
		ASSERT_THAT(IsTrue(SystemRef.IsValid()));

		SystemRef.SetMeshTransform(MeshOffset * TestTransformA);
		SystemRef.SetHostTransform(TestTransformA);
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, MeshVariableName), MeshOffset * TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, HostVariableName), TestTransformA)));

		SystemRef.SetMeshTransform(MeshOffset * TestTransformB);
		SystemRef.SetHostTransform(TestTransformB);
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, MeshVariableName), MeshOffset * TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, HostVariableName), TestTransformB)));

		SystemRef.Reset();
	}

	TEST_METHOD(InvalidReferenceIgnoresTransforms)
	{
		using namespace TransformNodeTests;
		FSystemReference Unset;
		Unset.SetMeshTransform(TestTransformA);
		Unset.SetHostTransform(TestTransformA);
		ASSERT_THAT(IsFalse(Unset.IsValid()));

		ASSERT_THAT(IsTrue(CreateSystem()));
		FSystemReference Released(FUAFSystemFactoryAsset_System(System), FUtils::GetWorld(), EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
		Released.Reset();
		Released.SetMeshTransform(TestTransformA);
		Released.SetHostTransform(TestTransformA);
		ASSERT_THAT(IsFalse(Released.IsValid()));
	}

	// Writers on worker threads race the game thread running events; every event sees one whole written value
	TEST_METHOD(SetTransformsFromAnyThread)
	{
		using namespace TransformNodeTests;
		ASSERT_THAT(IsTrue(CreateSystem()));
		FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), FUtils::GetWorld(), EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
		ASSERT_THAT(IsTrue(SystemRef.IsValid()));

		std::atomic<bool> bStop = false;
		TArray<UE::Tasks::FTask> Writers;
		for (int32 WriterIndex = 0; WriterIndex < 4; ++WriterIndex)
		{
			Writers.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [&SystemRef, &bStop, WriterIndex]()
			{
				for (int32 Iteration = WriterIndex; !bStop.load(); ++Iteration)
				{
					const FTransform& Transform = (Iteration % 2 == 0) ? TestTransformA : TestTransformB;
					SystemRef.SetMeshTransform(Transform);
					SystemRef.SetHostTransform(Transform);
				}
			}));
		}

		int32 TornReads = 0;
		for (int32 FrameIndex = 0; FrameIndex < 200; ++FrameIndex)
		{
			SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
			for (const TCHAR* VariableName : { MeshVariableName, HostVariableName })
			{
				const TOptional<FTransform> Read = ReadTransformVariable(SystemRef, System, VariableName);
				const bool bWhole = TransformsNearlyEqual(Read, TestTransformA) || TransformsNearlyEqual(Read, TestTransformB) || TransformsNearlyEqual(Read, FTransform::Identity);
				TornReads += bWhole ? 0 : 1;
			}
		}
		bStop = true;
		UE::Tasks::Wait(Writers);
		ASSERT_THAT(AreEqual(0, TornReads));

		UE::Tasks::Launch(UE_SOURCE_LOCATION, [&SystemRef]()
		{
			SystemRef.SetMeshTransform(TestTransformB);
			SystemRef.SetHostTransform(TestTransformB);
		}).Wait();
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, MeshVariableName), TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, HostVariableName), TestTransformB)));
		SystemRef.Reset();
	}

	// A committed transaction publishes its transforms and an aborted one does not. Needs the AutoRTFM runtime.
	TEST_METHOD(SetTransformsInsideTransaction)
	{
		using namespace TransformNodeTests;
		if (!AutoRTFM::ForTheRuntime::IsAutoRTFMRuntimeEnabled())
		{
			AddInfo(TEXT("AutoRTFM runtime is disabled in this build; transaction semantics are not exercised."));
			return;
		}

		ASSERT_THAT(IsTrue(CreateSystem()));
		FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), FUtils::GetWorld(), EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
		ASSERT_THAT(IsTrue(SystemRef.IsValid()));

		AutoRTFM::Transact([&SystemRef]()
		{
			SystemRef.SetMeshTransform(TestTransformA);
			SystemRef.SetHostTransform(TestTransformA);
		});
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, MeshVariableName), TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, HostVariableName), TestTransformA)));

		AutoRTFM::Transact([&SystemRef]()
		{
			SystemRef.SetMeshTransform(TestTransformB);
			SystemRef.SetHostTransform(TestTransformB);
			AutoRTFM::AbortTransaction();
		});
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, MeshVariableName), TestTransformA)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(ReadTransformVariable(SystemRef, System, HostVariableName), TestTransformA)));
		SystemRef.Reset();
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
