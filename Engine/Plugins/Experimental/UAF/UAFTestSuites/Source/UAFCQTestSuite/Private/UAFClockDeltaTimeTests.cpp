// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "Coverage/UAFVariablesTestTypes.h"

#include "AnimNextTest.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopedCVar.h"
#include "Misc/ScopeExit.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/SystemReference.h"
#include "RigVMFunctions/Animation/RigVMFunction_GetDeltaTime.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAFTestsUtilities.h"
#include "Variables/UAFInputVariableContext.h"

// A unity build merges this module's test files, so the helpers keep to their own namespace
namespace UE::UAF::Tests::ClockDeltaTime
{
	constexpr float FrameDelta = 0.1f;
	constexpr float ActorTimeDilation = 0.5f;
	constexpr float PlayRate = 2.0f;

	// Initial values of the variables, so a read of a write that never ran fails the checks
	constexpr float Unwritten = -1.0f;

	const TCHAR* const EventDeltaName = TEXT("EventDelta");
	const TCHAR* const DeltaFunctionName = TEXT("GetFrameDelta");
	const TCHAR* const CurveName = TEXT("ClockCurve");

	// Builds a System whose PrePhysics event runs an anim graph, then writes Delta Time to the Output variable EventDelta. In the graph,
	// a Modify Curve node binds CurveName to the System function GetFrameDelta, under a Scale Play Rate node when InPlayRate is set.
	inline FString BuildClockSystem(UUAFSystem*& OutSystem, TOptional<float> InPlayRate = {})
	{
		using namespace UE::UAF::Coverage::VariablesSystems;

		UUAFSystem* System = CreateSystem(TEXT("Sys_ClockDeltaTime"));
		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		if (System == nullptr || SkeletalMesh == nullptr)
		{
			return TEXT("System or test mesh creation failed");
		}
		OutSystem = System;

		if (AddFloat(System, EventDeltaName, TEXT("-1.0"), EUAFVariableScope::Output) == nullptr
			|| !UAFTestsUtilities::AddDeltaTimeFunction(System, DeltaFunctionName))
		{
			return TEXT("Variable or function creation failed");
		}

		const FUAFPropertyBinding Binding = UAFTestsUtilities::MakeSystemFunctionBinding(System, DeltaFunctionName);
		TInstancedStruct<FUAFAnimNodeDesc> Tree = MakeModifyCurveDesc(FName(CurveName), Unwritten, &Binding,
			MakeSequencePlayerDesc(MakeTestSequence(SkeletalMesh->GetSkeleton())));
		if (InPlayRate.IsSet())
		{
			TInstancedStruct<FUAFAnimNodeDesc> ScalePlayRate;
			FUAFScalePlayRateNodeDesc& ScalePlayRateDesc = ScalePlayRate.InitializeAs<FUAFScalePlayRateNodeDesc>();
			ScalePlayRateDesc.PlayRateMultiplier.SetConstantValue(InPlayRate.GetValue());
			ScalePlayRateDesc.Input = MoveTemp(Tree);
			Tree = MoveTemp(ScalePlayRate);
		}
		FString RunNodeName;
		FString Error = BuildAnimNodeSystem(System, Tree, RunNodeName);
		if (!Error.IsEmpty())
		{
			return Error;
		}

		URigVMController* Controller = GetMainController(System);
		const URigVMUnitNode* WriteNode = nullptr;
		for (const URigVMNode* Node : Controller->GetGraph()->GetNodes())
		{
			const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node);
			if (UnitNode != nullptr && UnitNode->GetScriptStruct() == FRigUnit_UAFWriteSystemOutput::StaticStruct())
			{
				WriteNode = UnitNode;
			}
		}

		URigVMUnitNode* DeltaNode = Controller->AddUnitNode(FRigVMFunction_GetDeltaTime::StaticStruct(), TEXT("Execute"), FVector2D(800, 200),
			FString(), false);
		URigVMVariableNode* SetDelta = Controller->AddVariableNode(EventDeltaName, TEXT("float"), nullptr, false, FString(), FVector2D(1000, 0),
			FString(), false);
		if (WriteNode == nullptr || DeltaNode == nullptr || SetDelta == nullptr)
		{
			return TEXT("Delta time node creation failed");
		}

		const bool bLinked =
			Controller->AddLink(WriteNode->GetName() + TEXT(".ExecuteContext"), SetDelta->GetName() + TEXT(".ExecuteContext"), false)
			&& Controller->AddLink(DeltaNode->GetName() + TEXT(".Result"), SetDelta->GetName() + TEXT(".Value"), false);
		if (!bLinked)
		{
			return TEXT("Delta time node linking failed");
		}

		Recompile(System);
		if (CompileState(System) != EAnimNextRigVMAssetState::CompiledWithSuccess)
		{
			return TEXT("The clock System did not compile cleanly");
		}
		return FString();
	}
}

// The System's base delta is the clock delta: the tick delta scaled by world and owning actor time dilation.
TEST_CLASS(FUAFClockDeltaTimeTests, "Animation.UAF.Functional")
{
	TArray<UObject*> Assets;
	UE::UAF::Coverage::VariablesSystems::FCoverageGameWorld GameWorld;

	AFTER_EACH()
	{
		GameWorld.Destroy();
		UE::UAF::Coverage::VariablesSystems::DeleteAssets(Assets);
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// Builds the clock System and ticks it on an actor with InTimeDilation for a few frames
	UUAFComponent* TickOnActor(float InTimeDilation, TOptional<float> InPlayRate = {})
	{
		using namespace UE::UAF::Coverage::VariablesSystems;
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFSystem* System = nullptr;
		const FString Error = BuildClockSystem(System, InPlayRate);
		Assets.Add(System);
		if (!Error.IsEmpty() || !GameWorld.Create(TEXT("UAFClockDeltaTime")))
		{
			return nullptr;
		}

		AActor* Actor = nullptr;
		UUAFComponent* Component = SpawnUAFActor(GameWorld.World, System, /*bInWithMesh=*/ true, Actor);
		if (Component == nullptr)
		{
			return nullptr;
		}
		Actor->CustomTimeDilation = InTimeDilation;
		GameWorld.Tick(3, FrameDelta);
		return Component;
	}

	// Runs one frame through FSystemReference::RunEvent, which tests use in place of the engine's tick
	static void RunFrame(const UE::UAF::FSystemReference& InSystem)
	{
		const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
		InSystem.RunEvent(PrePhysics, UE::UAF::Tests::ClockDeltaTime::FrameDelta);
		if (InSystem.GetLastUserEventName() != PrePhysics)
		{
			InSystem.RunEvent(InSystem.GetLastUserEventName(), UE::UAF::Tests::ClockDeltaTime::FrameDelta);
		}
	}

	static float ReadOutput(const UE::UAF::FSystemReference& InSystem, const UUAFSystem* InProvider, const TCHAR* InName)
	{
		float Value = -1000.0f;
		InSystem.ReadVariable(FUAFOutputVariableReference::FromName(InName, InProvider), FAnimNextParamType::GetType<float>(),
			[&Value](TConstArrayView<uint8> InData)
			{
				if (InData.Num() == sizeof(float))
				{
					FMemory::Memcpy(&Value, InData.GetData(), sizeof(float));
				}
			});
		return Value;
	}

	// The engine dilates only component ticks by the owner's CustomTimeDilation, and System events are plain tick functions
	TEST_METHOD(OwnerTimeDilation_ScalesTheSystemDeltaTime)
	{
		using namespace UE::UAF::Coverage::VariablesSystems;
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFComponent* Component = TickOnActor(ActorTimeDilation);
		ASSERT_THAT(IsNotNull(Component));

		const UUAFSystem* System = CastChecked<UUAFSystem>(Assets[0]);
		ASSERT_THAT(IsNear(FrameDelta * ActorTimeDilation, ReadOutputFloat(Component, EventDeltaName, System), UE_KINDA_SMALL_NUMBER));
	}

	// The anim graph is updated inside the event, and a function bound in it runs on the System's clock delta time
	TEST_METHOD(FunctionBoundOnAnAnimNode_RunsOnTheSystemDeltaTime)
	{
		using namespace UE::UAF::Coverage::VariablesSystems;
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFComponent* Component = TickOnActor(ActorTimeDilation);
		ASSERT_THAT(IsNotNull(Component));

		// Read before ReadOutputCurve ticks again. Its task runs before that frame's event, so it reads the same frame's pose.
		const UUAFSystem* System = CastChecked<UUAFSystem>(Assets[0]);
		const float EventDelta = ReadOutputFloat(Component, EventDeltaName, System);
		ASSERT_THAT(IsNear(FrameDelta * ActorTimeDilation, EventDelta, UE_KINDA_SMALL_NUMBER));

		float CurveValue = 0.0f;
		bool bCurveFound = false;
		bool bTaskRan = false;
		ReadOutputCurve(Component, GameWorld, FName(CurveName), CurveValue, bCurveFound, bTaskRan);
		ASSERT_THAT(IsTrue(bTaskRan));
		ASSERT_THAT(IsTrue(bCurveFound));
		ASSERT_THAT(IsNear(EventDelta, CurveValue, UE_KINDA_SMALL_NUMBER));
	}

	// Play rates scale the anim graph's delta, not the clock, so a function bound under one still runs on the clock delta time
	TEST_METHOD(FunctionBoundUnderAPlayRate_RunsOnTheClockDeltaTime)
	{
		using namespace UE::UAF::Coverage::VariablesSystems;
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFComponent* Component = TickOnActor(ActorTimeDilation, PlayRate);
		ASSERT_THAT(IsNotNull(Component));

		float CurveValue = 0.0f;
		bool bCurveFound = false;
		bool bTaskRan = false;
		ReadOutputCurve(Component, GameWorld, FName(CurveName), CurveValue, bCurveFound, bTaskRan);
		ASSERT_THAT(IsTrue(bTaskRan));
		ASSERT_THAT(IsTrue(bCurveFound));
		ASSERT_THAT(IsNear(FrameDelta * ActorTimeDilation, CurveValue, UE_KINDA_SMALL_NUMBER));
	}

	TEST_METHOD(ApplyActorTimeDilationOff_RestoresTheUndilatedDeltaTime)
	{
		using namespace UE::UAF::Coverage::VariablesSystems;
		using namespace UE::UAF::Tests::ClockDeltaTime;

		ASSERT_THAT(IsNotNull(IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.ApplyActorTimeDilation"))));
		const FScopedCVar<int32> ApplyActorTimeDilation(TEXT("a.UAF.ApplyActorTimeDilation"), 0);

		UUAFComponent* Component = TickOnActor(ActorTimeDilation);
		ASSERT_THAT(IsNotNull(Component));

		const UUAFSystem* System = CastChecked<UUAFSystem>(Assets[0]);
		ASSERT_THAT(IsNear(FrameDelta, ReadOutputFloat(Component, EventDeltaName, System), UE_KINDA_SMALL_NUMBER));
	}

	// Hosts such as Mass have no actor, so their delta is the tick delta as it was
	TEST_METHOD(NoOwningActor_LeavesTheDeltaTimeUnchanged)
	{
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFSystem* System = nullptr;
		ASSERT_THAT(AreEqual(FString(), BuildClockSystem(System)));
		Assets.Add(System);
		ASSERT_THAT(IsTrue(GameWorld.Create(TEXT("UAFClockDeltaTimeNoOwner"))));

		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GameWorld.World, EAnimNextModuleInitMethod::None,
			UE::UAF::FUAFInputVariableContext::Create());
		ASSERT_THAT(IsTrue(SystemRef.IsValid()));
		ON_SCOPE_EXIT { SystemRef.Reset(); };

		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			RunFrame(SystemRef);
		}
		ASSERT_THAT(IsNear(FrameDelta, ReadOutput(SystemRef, System, EventDeltaName), UE_KINDA_SMALL_NUMBER));
	}

	// Tests drive Systems through RunEvent rather than the engine's tick, and the dilation must apply there too
	TEST_METHOD(RunEvent_AppliesTheOwnerTimeDilation)
	{
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFSystem* System = nullptr;
		ASSERT_THAT(AreEqual(FString(), BuildClockSystem(System)));
		Assets.Add(System);
		ASSERT_THAT(IsTrue(GameWorld.Create(TEXT("UAFClockDeltaTimeRunEvent"))));

		AActor* Actor = GameWorld.World->SpawnActor<AActor>();
		ASSERT_THAT(IsNotNull(Actor));
		Actor->CustomTimeDilation = ActorTimeDilation;
		// Left unregistered, so the System below is the only one it hosts
		UUAFComponent* Host = NewObject<UUAFComponent>(Actor);

		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), Host, EAnimNextModuleInitMethod::None,
			UE::UAF::FUAFInputVariableContext::Create());
		ASSERT_THAT(IsTrue(SystemRef.IsValid()));
		SystemRef.BindClockToProvider(*Host);
		ON_SCOPE_EXIT { SystemRef.Reset(); };

		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			RunFrame(SystemRef);
		}
		ASSERT_THAT(IsNear(FrameDelta * ActorTimeDilation, ReadOutput(SystemRef, System, EventDeltaName), UE_KINDA_SMALL_NUMBER));
	}

	// An event run by name runs on the delta its caller passes and leaves the stored clock as it is, so the frame's later events
	// see the same clock
	TEST_METHOD(RunEventByName_KeepsTheFrameClock)
	{
		using namespace UE::UAF::Tests::ClockDeltaTime;

		UUAFSystem* System = nullptr;
		ASSERT_THAT(AreEqual(FString(), BuildClockSystem(System)));
		Assets.Add(System);
		ASSERT_THAT(IsTrue(GameWorld.Create(TEXT("UAFClockDeltaTimeRunEventByName"))));

		AActor* Actor = GameWorld.World->SpawnActor<AActor>();
		ASSERT_THAT(IsNotNull(Actor));
		Actor->CustomTimeDilation = ActorTimeDilation;
		UUAFComponent* Host = NewObject<UUAFComponent>(Actor);

		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), Host, EAnimNextModuleInitMethod::None,
			UE::UAF::FUAFInputVariableContext::Create());
		ASSERT_THAT(IsTrue(SystemRef.IsValid()));
		SystemRef.BindClockToProvider(*Host);
		ON_SCOPE_EXIT { SystemRef.Reset(); };

		// RunEventByName needs an initialized System, and a delta unlike the frame's would show a refresh
		RunFrame(SystemRef);
		ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 2.0f * FrameDelta)));
		ASSERT_THAT(IsNear(FrameDelta * ActorTimeDilation, SystemRef.Ptr->GetClockDeltaTime(), UE_KINDA_SMALL_NUMBER));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
