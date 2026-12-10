// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for the UAF Control Rig node and the IK Rig retarget registration (UAF coverage plan).

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "UAFRigEvalHarness.h"

#include "AnimNextTest.h"
#include "BindableValue/UAFBindableTypes.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigAssetFactory.h"
#include "ControlRigBlueprintFactory.h"
#include "ObjectTools.h"
#include "RigVMEditorAsset.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigRuntimeAsset.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FeedbackContext.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMPropertyBag.h"
#include "RigVMTypeUtils.h"
#include "StructUtils/PropertyBag.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#include "UAF/AnimOps/UAFRetargetMethodDesc.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "AnimationDataSource.h"
#include "AnimNode/RigUnit_UAFGetScaledDeltaTime.h"
#include "RigUnit_UAFControlRigGetScaledDeltaTime.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAFAssetInstance.h"
#include "UAFScaledDeltaTimeDataSource.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "RigVMFunctions/Animation/RigVMFunction_GetDeltaTime.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Param/ParamType.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "UncookedOnlyUtils.h"

#include "UAFCoverageCommon.h"
#include "UAFScopedContentFolder.h"

namespace UE::UAF::Coverage::ControlRig
{
	// Returns a reflected member that C++ access rules hide from this test (same approach as UAFControlRigNodeTest.cpp), or null when the struct has no such member
	template<typename TValue>
	TValue* GetReflectedMember(const UStruct& Struct, void* Container, const FName MemberName)
	{
		const FProperty* Property = Struct.FindPropertyByName(MemberName);
		return Property != nullptr ? Property->ContainerPtrToValuePtr<TValue>(Container) : nullptr;
	}

	inline FInstancedPropertyBag* GetInputBindings(FUAFControlRigDesc& Desc)
	{
		return GetReflectedMember<FInstancedPropertyBag>(*FUAFControlRigDesc::StaticStruct(), &Desc, TEXT("InputBindings"));
	}

	// The bindable struct a refresh chose for a variable or control, or null when it made no binding (no pin)
	inline const UObject* GetBindingType(const FInstancedPropertyBag& Bindings, const FName Name)
	{
		const FPropertyBagPropertyDesc* PropertyDesc = Bindings.FindPropertyDescByName(Name);
		return PropertyDesc != nullptr ? PropertyDesc->ValueTypeObject.Get() : nullptr;
	}

	inline FRigVMPropertyDescription MakeVariable(const FName Name, const FString& CPPType, EPropertyFlags ExtraFlags = CPF_None)
	{
		return FRigVMPropertyDescription(Name, CPPType, nullptr, FString(), CPF_Edit | CPF_BlueprintVisible | ExtraFlags, TMap<FName, FString>());
	}

	// A graph-less runtime Control Rig asset with the given variables (mirrors UAFControlRigNodeTest.cpp MakeRigAsset). Empty when a reflected member is missing
	inline TStrongObjectPtr<UControlRigRuntimeAsset> MakeRigAsset(const TArray<FRigVMPropertyDescription>& Variables)
	{
		UControlRigRuntimeAsset* Asset = NewObject<UControlRigRuntimeAsset>(GetTransientPackage(), NAME_None, RF_Transient);
		TObjectPtr<URigVM>* VM = GetReflectedMember<TObjectPtr<URigVM>>(*URigVMRuntimeAsset::StaticClass(), Asset, TEXT("VM"));
		FRigVMPropertyBag* VariableBag = GetReflectedMember<FRigVMPropertyBag>(*URigVMRuntimeAsset::StaticClass(), Asset, TEXT("Variables"));
		if (VM == nullptr || VariableBag == nullptr)
		{
			return TStrongObjectPtr<UControlRigRuntimeAsset>();
		}
		*VM = NewObject<URigVM>(Asset);
		Asset->SetHierarchy(NewObject<URigHierarchy>(Asset));
		VariableBag->AddProperties(Variables);
		return TStrongObjectPtr<UControlRigRuntimeAsset>(Asset);
	}

	inline FRigElementKey AddControl(URigHierarchy* Hierarchy, const FName Name, ERigControlType Type)
	{
		FRigControlSettings Settings;
		Settings.ControlType = Type;
		Settings.AnimationType = ERigControlAnimationType::AnimationControl;
		return Hierarchy->GetController(true)->AddControl(Name, FRigElementKey(), Settings, Settings.GetIdentityValue(), FTransform::Identity, FTransform::Identity, false, false);
	}

	// A legacy Control Rig blueprint (the kind the Control Rig editor authors) in a unique /Temp package
	inline UControlRigBlueprint* MakeLegacyRig(const TCHAR* InBaseName)
	{
		const FString PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(FString(TEXT("/Temp/UAFCov_")) + InBaseName)).ToString();
		UPackage* Package = CreatePackage(*PackageName);
		UControlRigBlueprintFactory* Factory = NewObject<UControlRigBlueprintFactory>();
		Factory->ParentClass = UControlRig::StaticClass();
		return Cast<UControlRigBlueprint>(Factory->FactoryCreateNew(UControlRigBlueprint::StaticClass(), Package, FName(InBaseName), RF_Public | RF_Standalone | RF_Transient, nullptr, GWarn));
	}

	inline void DiscardLegacyRig(UControlRigBlueprint* RigBlueprint)
	{
		if (RigBlueprint != nullptr)
		{
			RigBlueprint->ClearFlags(RF_Standalone | RF_Public);
			RigBlueprint->MarkAsGarbage();
		}
	}

	// Builds a transient UUAFSystem running InRoot through Run Anim Node -> Write System Output on PrePhysics
	// (same graph as UAFAnimNodeEvalCQTests.cpp BuildAnimNodeTestSystem). InMakeRoot receives the system first so the
	// tree can bind to system variables. Returns an error description, empty on success.
	inline FString BuildRunAnimNodeSystem(TFunctionRef<TInstancedStruct<FUAFAnimNodeDesc>(UUAFSystem*)> InMakeRoot, UUAFSystem*& OutSystem)
	{
		UUAFSystem* System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return TEXT("UUAFSystem creation failed");
		}

		UUAFSystem_EditorData* SystemED = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(SystemED);
		if (ClientHost == nullptr)
		{
			return TEXT("System editor data has no RigVM client host");
		}
		URigVMGraph* RigVMGraph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* EdGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(RigVMGraph));

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunNode = UAFTestsUtilities::AddUnitNode(EdGraph, FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
		if (RunNode == nullptr)
		{
			return TEXT("Run Anim Node creation failed");
		}

		{
			FUAFAnimNodeDescEx DescEx;
			DescEx.SetBase(InMakeRoot(System));
			FString DefaultValue;
			FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &DescEx, nullptr, nullptr, PPF_None, nullptr);
			URigVMController* Controller = ClientHost->GetController(RigVMGraph);
			if (Controller == nullptr || !Controller->SetPinDefaultValue(RunNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false))
			{
				return TEXT("Setting the AnimNode pin default failed");
			}
		}

		TArray<UEdGraphPin*> WriteFromPins;
		UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(EdGraph, FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WriteFromPins, FVector2f(600.0f, 0.0f));
		if (WriteNode == nullptr)
		{
			return TEXT("Write System Output node creation failed");
		}

		if (!UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunNode->GetFName().ToString() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::AddLink(System, RunNode->GetFName().ToString() + TEXT(".ExecuteContext"), WriteNode->GetFName().ToString() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::AddLink(System, RunNode->GetFName().ToString() + TEXT(".Result"), WriteNode->GetFName().ToString() + TEXT(".Value")))
		{
			return TEXT("Graph link creation failed");
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);

		OutSystem = System;
		return FString();
	}

	inline UControlRig* FindControlRigOuteredTo(UObject* HostObject)
	{
		TArray<UObject*> Inner;
		GetObjectsWithOuter(HostObject, Inner, EGetObjectsFlags::None);
		for (UObject* Object : Inner)
		{
			if (UControlRig* Rig = Cast<UControlRig>(Object))
			{
				return Rig;
			}
		}
		return nullptr;
	}

	inline TOptional<float> ReadRigFloat(UControlRig* Rig, const FName Name)
	{
		if (Rig == nullptr)
		{
			return {};
		}
		const FRigVMExternalVariable Variable = Rig->GetPublicVariableByName(Name);
		if (!Variable.IsValid() || Variable.GetMemory() == nullptr)
		{
			return {};
		}
		return *reinterpret_cast<const float*>(Variable.GetMemory());
	}

	inline constexpr float ScaledDeltaTimeFrameDelta = 0.1f;
	inline const FName ObservedDeltaName(TEXT("ObservedDelta"));
	inline const FName ObservedValidName(TEXT("ObservedValid"));
	inline const FName ObservedRigDeltaName(TEXT("ObservedRigDelta"));

	// Makes the rig's Forwards Solve write Get Scaled Delta Time into the private variables ObservedDelta and ObservedValid, and its own
	// Delta Time into ObservedRigDelta. The rig zeroes its Delta Time once it has run, so it can only be observed during the run.
	inline bool AddScaledDeltaTimeReader(UControlRigBlueprint* RigBlueprint)
	{
		if (RigBlueprint->AddMemberVariable(ObservedDeltaName, TEXT("float"), /*bIsPublic*/ false, /*bIsReadOnly*/ false, TEXT("-1.0")).IsNone()
			|| RigBlueprint->AddMemberVariable(ObservedValidName, TEXT("bool"), /*bIsPublic*/ false, /*bIsReadOnly*/ false, TEXT("False")).IsNone()
			|| RigBlueprint->AddMemberVariable(ObservedRigDeltaName, TEXT("float"), /*bIsPublic*/ false, /*bIsReadOnly*/ false, TEXT("-1.0")).IsNone())
		{
			return false;
		}

		URigVMController* Controller = RigBlueprint->GetOrCreateController();
		if (Controller == nullptr)
		{
			return false;
		}

		URigVMNode* BeginNode = nullptr;
		for (URigVMNode* Node : Controller->GetGraph()->GetNodes())
		{
			const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node);
			if (UnitNode != nullptr && UnitNode->GetScriptStruct() == FRigUnit_BeginExecution::StaticStruct())
			{
				BeginNode = Node;
			}
		}
		if (BeginNode == nullptr)
		{
			BeginNode = Controller->AddUnitNode(FRigUnit_BeginExecution::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		}

		URigVMUnitNode* ReadNode = Controller->AddUnitNode(FRigUnit_UAFControlRigGetScaledDeltaTime::StaticStruct(), TEXT("Execute"),
			FVector2D(0.0, 200.0), FString(), false);
		URigVMVariableNode* SetDelta = Controller->AddVariableNode(ObservedDeltaName, TEXT("float"), nullptr, /*bIsGetter*/ false, FString(),
			FVector2D(300.0, 0.0), FString(), false);
		URigVMVariableNode* SetValid = Controller->AddVariableNode(ObservedValidName, TEXT("bool"), nullptr, /*bIsGetter*/ false, FString(),
			FVector2D(600.0, 0.0), FString(), false);
		URigVMUnitNode* RigDeltaNode = Controller->AddUnitNode(FRigVMFunction_GetDeltaTime::StaticStruct(), TEXT("Execute"),
			FVector2D(600.0, 200.0), FString(), false);
		URigVMVariableNode* SetRigDelta = Controller->AddVariableNode(ObservedRigDeltaName, TEXT("float"), nullptr, /*bIsGetter*/ false,
			FString(), FVector2D(900.0, 0.0), FString(), false);
		if (BeginNode == nullptr || ReadNode == nullptr || SetDelta == nullptr || SetValid == nullptr || RigDeltaNode == nullptr
			|| SetRigDelta == nullptr)
		{
			return false;
		}

		return Controller->AddLink(BeginNode->FindExecutePin(), SetDelta->FindExecutePin(), false)
			&& Controller->AddLink(SetDelta->FindExecutePin(), SetValid->FindExecutePin(), false)
			&& Controller->AddLink(SetValid->FindExecutePin(), SetRigDelta->FindExecutePin(), false)
			&& Controller->AddLink(RigDeltaNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_GetDeltaTime, Result)),
				SetRigDelta->FindPin(TEXT("Value")), false)
			&& Controller->AddLink(ReadNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_UAFControlRigGetScaledDeltaTime, ScaledDeltaTime)),
				SetDelta->FindPin(TEXT("Value")), false)
			&& Controller->AddLink(ReadNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_UAFControlRigGetScaledDeltaTime, bValid)),
				SetValid->FindPin(TEXT("Value")), false);
	}

	// What RunRigUnderAPlayRate saw
	struct FScaledDeltaTimeRun
	{
		bool bRigCreated = false;
		bool bHasDataSource = false;
		float ObservedDelta = -2.0f;
		bool bObservedValid = false;
	};

	// Creates the rig through a Control Rig node, updates the node under InPlayRate and runs the rig once
	inline FScaledDeltaTimeRun RunRigUnderAPlayRate(UClass* InRigClass, float InPlayRate)
	{
		FScaledDeltaTimeRun Run;
		if (InRigClass == nullptr)
		{
			return Run;
		}

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(FControlRigAssetStrongReference(TSubclassOf<UControlRig>(InRigClass)));

		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFCov_ScaledDeltaTimeHost"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, ScaledDeltaTimeFrameDelta);
			Node = Desc.CreateInstance(Context);
			UControlRig* ControlRig = FindControlRigOuteredTo(HostObject.Get());
			if (ControlRig != nullptr)
			{
				Run.bRigCreated = true;
				Run.bHasDataSource = ControlRig->GetDataSourceRegistry()->ContainsSource(UUAFScaledDeltaTimeDataSource::Key);

				Context.PushPlayRate(InPlayRate);
				static_cast<FUAFControlRig*>(Node.GetReference())->PreUpdate(Context);
				Context.PopPlayRate();
				ControlRig->Evaluate_AnyThread();

				if (const FFloatProperty* DeltaProperty = FindFProperty<FFloatProperty>(ControlRig->GetClass(), ObservedDeltaName))
				{
					Run.ObservedDelta = DeltaProperty->GetPropertyValue_InContainer(ControlRig);
				}
				if (const FBoolProperty* ValidProperty = FindFProperty<FBoolProperty>(ControlRig->GetClass(), ObservedValidName))
				{
					Run.bObservedValid = ValidProperty->GetPropertyValue_InContainer(ControlRig);
				}
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}
		return Run;
	}
}

TEST_CLASS(FUAFControlRigTests, "Animation.UAF.Coverage.ControlRig")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// CovID: G4-006 - Rotator public control is not exposed; Transform and Euler Transform are
	TEST_METHOD(RotatorControlGetsNoPin_TransformAndEulerTransformDo)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::ControlRig;

		USkeletalMesh* Mesh = Coverage::RigEval::LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));

		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset({});
		ASSERT_THAT(IsNotNull(Asset.Get(), TEXT("Rig asset created")));
		URigHierarchy* Hierarchy = Asset->GetHierarchy();
		ASSERT_THAT(IsTrue(AddControl(Hierarchy, TEXT("CovRotator"), ERigControlType::Rotator).IsValid(), TEXT("Rotator control added")));
		ASSERT_THAT(IsTrue(AddControl(Hierarchy, TEXT("CovTransform"), ERigControlType::Transform).IsValid(), TEXT("Transform control added")));
		ASSERT_THAT(IsTrue(AddControl(Hierarchy, TEXT("CovEuler"), ERigControlType::EulerTransform).IsValid(), TEXT("EulerTransform control added")));
		ASSERT_THAT(IsTrue(AddControl(Hierarchy, TEXT("CovFloat"), ERigControlType::Float).IsValid(), TEXT("Float control added")));

		// Controls are read from a template rig built against a skeleton, so the node needs one
		FUAFControlRigDesc Desc;
		Desc.SetSkeleton(Mesh->GetSkeleton());
		Desc.SetControlRigReference(FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(Asset.Get())));

		const FInstancedPropertyBag* Bindings = GetInputBindings(Desc);
		ASSERT_THAT(IsNotNull(Bindings, TEXT("Desc has reflected InputBindings")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovFloat")) == FBindableFloat::StaticStruct(), TEXT("Sanity: a public Float control gets a float pin")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovTransform")) == FBindableTransform::StaticStruct(), TEXT("A Transform control gets a transform pin")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovEuler")) == FBindableTransform::StaticStruct(), TEXT("An Euler Transform control gets a transform pin")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovRotator")) == nullptr, TEXT("A Rotator control gets no pin (documented gotcha)")));
	}

	// CovID: G4-007 - Read-only (BlueprintReadOnly) public rig variable is not exposed (legacy Control Rig blueprint)
	TEST_METHOD(ReadOnlyPublicVariableGetsNoPin_LegacyRig)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::ControlRig;

		UControlRigBlueprint* RigBlueprint = MakeLegacyRig(TEXT("CR_ReadOnly"));
		ASSERT_THAT(IsNotNull(RigBlueprint, TEXT("Legacy Control Rig blueprint created")));
		ON_SCOPE_EXIT { DiscardLegacyRig(RigBlueprint); };

		ASSERT_THAT(AreEqual(FName(TEXT("CovWritable")), RigBlueprint->AddMemberVariable(TEXT("CovWritable"), TEXT("float"), /*bIsPublic*/ true, /*bIsReadOnly*/ false, TEXT("1.0"))));
		ASSERT_THAT(AreEqual(FName(TEXT("CovReadOnly")), RigBlueprint->AddMemberVariable(TEXT("CovReadOnly"), TEXT("float"), /*bIsPublic*/ true, /*bIsReadOnly*/ true, TEXT("2.0"))));
		FKismetEditorUtilities::CompileBlueprint(RigBlueprint);

		UClass* RigClass = RigBlueprint->GeneratedClass;
		ASSERT_THAT(IsNotNull(RigClass, TEXT("The rig compiled to a class")));

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(FControlRigAssetStrongReference(TSubclassOf<UControlRig>(RigClass)));

		const FInstancedPropertyBag* Bindings = GetInputBindings(Desc);
		ASSERT_THAT(IsNotNull(Bindings, TEXT("Desc has reflected InputBindings")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovWritable")) == FBindableFloat::StaticStruct(), TEXT("The writable public float gets a pin")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovReadOnly")) == nullptr, TEXT("The read-only public float gets no pin")));
	}

	// The UAF Get Scaled Delta Time runs on the UAF execute context, which a Control Rig graph doesn't derive from, so a rig can't place
	// it. A rig reads the delta scaled by the play rates above its UAF Control Rig node through the Control Rig Get Scaled Delta Time.
	TEST_METHOD(UAFGetScaledDeltaTime_CannotBePlacedInAControlRig_ControlRigGetScaledDeltaTimeCan)
	{
		using namespace UE::UAF::Coverage::ControlRig;

		UControlRigBlueprint* RigBlueprint = MakeLegacyRig(TEXT("CR_UAFNodePlacement"));
		ASSERT_THAT(IsNotNull(RigBlueprint, TEXT("Legacy Control Rig blueprint created")));
		ON_SCOPE_EXIT { DiscardLegacyRig(RigBlueprint); };

		URigVMController* Controller = RigBlueprint->GetOrCreateController();
		ASSERT_THAT(IsNotNull(Controller, TEXT("The rig's graph has a controller")));

		TestRunner->AddExpectedMessagePlain(TEXT("ExecuteContext struct 'AnimNextExecuteContext' is not supported"), ELogVerbosity::Error,
			EAutomationExpectedMessageFlags::Contains, 1);
		ASSERT_THAT(IsNull(Controller->AddUnitNode(FRigUnit_UAFGetScaledDeltaTime::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector,
			FString(), false), TEXT("The rig refuses the UAF Get Scaled Delta Time")));
		ASSERT_THAT(IsNotNull(Controller->AddUnitNode(FRigUnit_UAFControlRigGetScaledDeltaTime::StaticStruct(), TEXT("Execute"),
			FVector2D::ZeroVector, FString(), false), TEXT("The rig accepts the Control Rig Get Scaled Delta Time")));
	}

	// A rig placing Get Scaled Delta Time and run by the UAF Control Rig node reads the node's delta, scaled by the play rate above it
	TEST_METHOD(GetScaledDeltaTime_InARigRunByUAF_ReadsTheScaledDeltaTime)
	{
		using namespace UE::UAF::Coverage::ControlRig;

		UControlRigBlueprint* RigBlueprint = MakeLegacyRig(TEXT("CR_ReadsScaledDeltaTime"));
		ASSERT_THAT(IsNotNull(RigBlueprint, TEXT("Legacy Control Rig blueprint created")));
		ON_SCOPE_EXIT { DiscardLegacyRig(RigBlueprint); };
		ASSERT_THAT(IsTrue(AddScaledDeltaTimeReader(RigBlueprint), TEXT("The rig's Forwards Solve writes Get Scaled Delta Time to variables")));
		FKismetEditorUtilities::CompileBlueprint(RigBlueprint);

		const FScaledDeltaTimeRun Run = RunRigUnderAPlayRate(RigBlueprint->GeneratedClass, 2.0f);
		ASSERT_THAT(IsTrue(Run.bRigCreated, TEXT("The node creates a rig instance")));
		ASSERT_THAT(IsTrue(Run.bHasDataSource, TEXT("A rig that reads the scaled delta time gets its data source")));
		ASSERT_THAT(IsTrue(Run.bObservedValid, TEXT("Get Scaled Delta Time finds the data source")));
		ASSERT_THAT(IsNear(ScaledDeltaTimeFrameDelta * 2.0f, Run.ObservedDelta, UE_KINDA_SMALL_NUMBER,
			TEXT("Get Scaled Delta Time reads the delta scaled by the play rate")));
	}

	// A rig run outside UAF has no data source, so the node returns 0 and false rather than a value that looks valid
	TEST_METHOD(GetScaledDeltaTime_InARigNotRunByUAF_ReturnsZero)
	{
		using namespace UE::UAF::Coverage::ControlRig;

		UControlRigBlueprint* RigBlueprint = MakeLegacyRig(TEXT("CR_ScaledDeltaTimeWithoutUAF"));
		ASSERT_THAT(IsNotNull(RigBlueprint, TEXT("Legacy Control Rig blueprint created")));
		ON_SCOPE_EXIT { DiscardLegacyRig(RigBlueprint); };
		ASSERT_THAT(IsTrue(AddScaledDeltaTimeReader(RigBlueprint), TEXT("The rig's Forwards Solve writes Get Scaled Delta Time to variables")));
		FKismetEditorUtilities::CompileBlueprint(RigBlueprint);

		TStrongObjectPtr<UControlRig> ControlRig(NewObject<UControlRig>(GetTransientPackage(), RigBlueprint->GeneratedClass));
		ControlRig->Initialize(true);
		ControlRig->SetDeltaTime(ScaledDeltaTimeFrameDelta);
		ControlRig->Evaluate_AnyThread();

		// The variables are private, so read through reflection rather than the rig's public variables
		const FFloatProperty* DeltaProperty = FindFProperty<FFloatProperty>(ControlRig->GetClass(), ObservedDeltaName);
		const FBoolProperty* ValidProperty = FindFProperty<FBoolProperty>(ControlRig->GetClass(), ObservedValidName);
		ASSERT_THAT(IsNotNull(DeltaProperty, TEXT("The rig has the delta time variable")));
		ASSERT_THAT(IsNotNull(ValidProperty, TEXT("The rig has the valid variable")));
		ASSERT_THAT(IsFalse(ValidProperty->GetPropertyValue_InContainer(ControlRig.Get()), TEXT("Without UAF there is no scaled delta time")));
		ASSERT_THAT(IsNear(0.0f, DeltaProperty->GetPropertyValue_InContainer(ControlRig.Get()), UE_KINDA_SMALL_NUMBER,
			TEXT("Get Scaled Delta Time returns 0")));
	}

	// End to end in a System on a time dilated actor: the rig advances at the clock delta time, which has the actor's time dilation
	// but not the play rate above the Control Rig node, and Get Scaled Delta Time reads the delta with the play rate applied
	TEST_METHOD(ControlRigInASystem_AdvancesAtTheClockDeltaTime_AndReadsTheScaledDeltaTime)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::ControlRig;
		using namespace UE::UAF::Coverage::RigEval;

		constexpr float TimeDilation = 0.5f;
		constexpr float PlayRate = 2.0f;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		TStrongObjectPtr<UAnimSequence> Sequence(MakeAnimatedSequence(Mesh->GetSkeleton(), TEXT("UAFCovCRClockDeltaTime")));

		UControlRigBlueprint* RigBlueprint = MakeLegacyRig(TEXT("CR_ClockDeltaTimeInASystem"));
		ASSERT_THAT(IsNotNull(RigBlueprint, TEXT("Legacy Control Rig blueprint created")));
		ON_SCOPE_EXIT { DiscardLegacyRig(RigBlueprint); };
		ASSERT_THAT(IsTrue(AddScaledDeltaTimeReader(RigBlueprint), TEXT("The rig's Forwards Solve writes Get Scaled Delta Time to variables")));
		FKismetEditorUtilities::CompileBlueprint(RigBlueprint);

		TInstancedStruct<FUAFAnimNodeDesc> RigNode;
		FUAFControlRigModifierDesc& RigDesc = RigNode.InitializeAs<FUAFControlRigModifierDesc>();
		RigDesc.Input = MakeSequencePlayer(Sequence.Get(), 0.0f);
		RigDesc.SetControlRigReference(FControlRigAssetStrongReference(TSubclassOf<UControlRig>(RigBlueprint->GeneratedClass)));

		TInstancedStruct<FUAFAnimNodeDesc> Tree;
		FUAFScalePlayRateNodeDesc& ScalePlayRateDesc = Tree.InitializeAs<FUAFScalePlayRateNodeDesc>();
		ScalePlayRateDesc.PlayRateMultiplier.SetConstantValue(PlayRate);
		ScalePlayRateDesc.Input = MoveTemp(RigNode);

		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovCRClockDeltaTime"))));
		const FAnimatedActor Animated = EvalWorld.Spawn(Mesh, Tree);
		ASSERT_THAT(IsNotNull(Animated.UAF));
		Animated.Actor->CustomTimeDilation = TimeDilation;
		EvalWorld.Tick(3, ScaledDeltaTimeFrameDelta);

		UControlRig* ControlRig = FindControlRigOuteredTo(Animated.UAF);
		ASSERT_THAT(IsNotNull(ControlRig, TEXT("The System instanced the rig")));
		// The variables are private, so read through reflection rather than the rig's public variables
		const FFloatProperty* RigDeltaProperty = FindFProperty<FFloatProperty>(ControlRig->GetClass(), ObservedRigDeltaName);
		const FFloatProperty* DeltaProperty = FindFProperty<FFloatProperty>(ControlRig->GetClass(), ObservedDeltaName);
		const FBoolProperty* ValidProperty = FindFProperty<FBoolProperty>(ControlRig->GetClass(), ObservedValidName);
		ASSERT_THAT(IsNotNull(RigDeltaProperty, TEXT("The rig has the rig delta time variable")));
		ASSERT_THAT(IsNotNull(DeltaProperty, TEXT("The rig has the delta time variable")));
		ASSERT_THAT(IsNotNull(ValidProperty, TEXT("The rig has the valid variable")));
		ASSERT_THAT(IsNear(ScaledDeltaTimeFrameDelta * TimeDilation, RigDeltaProperty->GetPropertyValue_InContainer(ControlRig),
			UE_KINDA_SMALL_NUMBER, TEXT("The rig advances at the clock delta time: the actor's time dilation, without the play rate")));
		ASSERT_THAT(IsTrue(ValidProperty->GetPropertyValue_InContainer(ControlRig), TEXT("Get Scaled Delta Time finds the data source")));
		ASSERT_THAT(IsNear(ScaledDeltaTimeFrameDelta * TimeDilation * PlayRate, DeltaProperty->GetPropertyValue_InContainer(ControlRig),
			UE_KINDA_SMALL_NUMBER, TEXT("Get Scaled Delta Time reads the clock delta time scaled by the play rate")));

		// The rig's data sources are made on a worker, and one left flagged Async would keep the world alive
		const TWeakObjectPtr<UWorld> WeakWorld(EvalWorld.World);
		EvalWorld.Teardown();
		ASSERT_THAT(IsFalse(WeakWorld.IsValid(), TEXT("The world is collected once torn down")));
	}

	// Rigs that don't read the scaled delta time pay nothing for it
	TEST_METHOD(GetScaledDeltaTime_RigWithoutTheNode_GetsNoDataSource)
	{
		using namespace UE::UAF::Coverage::ControlRig;

		UControlRigBlueprint* RigBlueprint = MakeLegacyRig(TEXT("CR_IgnoresScaledDeltaTime"));
		ASSERT_THAT(IsNotNull(RigBlueprint, TEXT("Legacy Control Rig blueprint created")));
		ON_SCOPE_EXIT { DiscardLegacyRig(RigBlueprint); };
		FKismetEditorUtilities::CompileBlueprint(RigBlueprint);

		const FScaledDeltaTimeRun Run = RunRigUnderAPlayRate(RigBlueprint->GeneratedClass, 2.0f);
		ASSERT_THAT(IsTrue(Run.bRigCreated, TEXT("The node creates a rig instance")));
		ASSERT_THAT(IsFalse(Run.bHasDataSource, TEXT("A rig without Get Scaled Delta Time gets no data source")));
	}

	// CovID: G4-007 - the same rule for a runtime (UControlRigRuntimeAsset) rig authored through its editor asset.
	// The writable half runs always; the read-only half is a known bug, see ReadOnlyPublicVariableGetsNoPin_RuntimeAsset_KnownBug.
	TEST_METHOD(WritablePublicVariableGetsPin_RuntimeAsset)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::ControlRig;

		const Coverage::FScopedCoverageContentFolder Folder(TEXT("/Game/__CovTest/ControlRig"));
		UControlRigRuntimeAsset* Asset = UControlRigAssetFactory::CreateNewControlRigAsset(Folder.GetPackageName(TEXT("CR_RuntimeWritable")));
		ASSERT_THAT(IsNotNull(Asset, TEXT("Runtime Control Rig asset created")));
		ON_SCOPE_EXIT { ObjectTools::DeleteObjectsUnchecked({ Asset }); };
		URigVMEditorAsset* EditorAsset = Cast<URigVMEditorAsset>(Asset->GetEditorAsset());
		ASSERT_THAT(IsNotNull(EditorAsset, TEXT("It has an editor asset")));
		ASSERT_THAT(AreEqual(FName(TEXT("CovWritable")), EditorAsset->AddMemberVariable(TEXT("CovWritable"), TEXT("float"), /*bIsPublic*/ true, /*bIsReadOnly*/ false, TEXT("1.0"))));

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(Asset)));
		const FInstancedPropertyBag* Bindings = GetInputBindings(Desc);
		ASSERT_THAT(IsNotNull(Bindings, TEXT("Desc has reflected InputBindings")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovWritable")) == FBindableFloat::StaticStruct(), TEXT("The writable public float gets a pin")));
	}

#if UAF_COVERAGE_KNOWN_BUGS
	// KNOWN BUG (G4-007): a read-only public variable on a runtime Control Rig asset (UControlRigRuntimeAsset, the
	// ControlRigAssetFactory path) still gets a Control Rig node pin. The read-only flag is lost before UAF sees it:
	// URigVMEditorAsset::AddMemberVariable(.., bIsReadOnly=true, ..) (RigVMEditorAsset.cpp:5012) goes through
	// FRigVMGraphVariableDescription, which has no read-only field, and RigVMVariableUtils::ExternalVariableFromRigVMVariableDescription
	// (RigVMVariableDescription.cpp ~line 48) always passes bReadOnly=false, so FRigVMExternalVariable::IsReadOnly() is false
	// and UAF's RefreshDescBindings (UAFControlRigDescRefresh.cpp) exposes it. Legacy ControlRigBlueprint rigs are fine
	// (see ReadOnlyPublicVariableGetsNoPin_LegacyRig). Repro: create a Control Rig asset, add a public read-only variable,
	// place it in a UAF Control Rig node: the variable shows as a pin.
	TEST_METHOD(ReadOnlyPublicVariableGetsNoPin_RuntimeAsset_KnownBug)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::ControlRig;

		const Coverage::FScopedCoverageContentFolder Folder(TEXT("/Game/__CovTest/ControlRig"));
		UControlRigRuntimeAsset* Asset = UControlRigAssetFactory::CreateNewControlRigAsset(Folder.GetPackageName(TEXT("CR_RuntimeReadOnly")));
		ASSERT_THAT(IsNotNull(Asset));
		ON_SCOPE_EXIT { ObjectTools::DeleteObjectsUnchecked({ Asset }); };
		URigVMEditorAsset* EditorAsset = Cast<URigVMEditorAsset>(Asset->GetEditorAsset());
		ASSERT_THAT(IsNotNull(EditorAsset));
		// The writable variable is the positive control: it proves the bindings were refreshed from this asset's variables
		ASSERT_THAT(AreEqual(FName(TEXT("CovWritable")), EditorAsset->AddMemberVariable(TEXT("CovWritable"), TEXT("float"), /*bIsPublic*/ true, /*bIsReadOnly*/ false, TEXT("1.0"))));
		ASSERT_THAT(AreEqual(FName(TEXT("CovReadOnly")), EditorAsset->AddMemberVariable(TEXT("CovReadOnly"), TEXT("float"), /*bIsPublic*/ true, /*bIsReadOnly*/ true, TEXT("2.0"))));

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(Asset)));
		const FInstancedPropertyBag* Bindings = GetInputBindings(Desc);
		ASSERT_THAT(IsNotNull(Bindings, TEXT("Desc has reflected InputBindings")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovWritable")) == FBindableFloat::StaticStruct(), TEXT("Sanity: the writable public float gets a pin")));
		ASSERT_THAT(IsTrue(GetBindingType(*Bindings, TEXT("CovReadOnly")) == nullptr, TEXT("The read-only public float gets no pin")));
	}
#endif // UAF_COVERAGE_KNOWN_BUGS

	// CovID: G4-014 - A Control Rig node with no (unloaded/unset) rig passes its input pose through unchanged
	TEST_METHOD(UnsetRigPassesInputPoseThrough)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		TStrongObjectPtr<UAnimSequence> Sequence(MakeAnimatedSequence(Mesh->GetSkeleton(), TEXT("UAFCovCRPassThrough")));

		const TInstancedStruct<FUAFAnimNodeDesc> Player = MakeSequencePlayer(Sequence.Get(), 0.4f);

		TInstancedStruct<FUAFAnimNodeDesc> RigNode;
		RigNode.InitializeAs<FUAFControlRigModifierDesc>();
		RigNode.GetMutable<FUAFControlRigModifierDesc>().Input = Player;
		ASSERT_THAT(IsFalse(RigNode.Get<FUAFControlRigModifierDesc>().GetControlRigReference().IsValid(), TEXT("No rig is assigned")));

		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovCRPassThrough"))));
		const FAnimatedActor Reference = EvalWorld.Spawn(Mesh, Player);
		const FAnimatedActor WithRig = EvalWorld.Spawn(Mesh, RigNode);
		ASSERT_THAT(IsNotNull(Reference.UAF));
		ASSERT_THAT(IsNotNull(WithRig.UAF));

		EvalWorld.Tick(3, 1.0e-4f);

		const TArray<FTransform> ReferencePose = Reference.GetLocalPose();
		const TArray<FTransform> RigPose = WithRig.GetLocalPose();
		const FCoveragePoseDelta VsRef = ComparePoses(ReferencePose, Mesh->GetRefSkeleton().GetRefBonePose());
		ASSERT_THAT(IsTrue(!VsRef.bSizeMismatch && VsRef.MaxRotationDeg > 1.0, FString(TEXT("Sanity: the sequence moves the pose away from the ref pose: ")) + ToString(VsRef)));

		const FCoveragePoseDelta Delta = ComparePoses(ReferencePose, RigPose);
		ASSERT_THAT(IsTrue(!Delta.bSizeMismatch && !Delta.bHasNaN && Delta.MaxTranslation < 1.0e-3 && Delta.MaxRotationDeg < 1.0e-3,
			FString(TEXT("Output of the rig-less Control Rig node equals its input: ")) + ToString(Delta)));
	}

	// CovID: G4-032 - IKRigUAF registers the IK Rig retarget method and its details customization (default load order)
	TEST_METHOD(IKRigRetargetMethodRegisteredWithUAF)
	{
		using namespace UE::UAF;

		ASSERT_THAT(IsTrue(FModuleManager::Get().IsModuleLoaded(TEXT("IKRigUAF")), TEXT("IKRigUAF module is loaded")));

		const UScriptStruct* MethodDesc = FindObject<UScriptStruct>(nullptr, TEXT("/Script/IKRigUAF.UAFIKRigRetargetMethodDesc"));
		ASSERT_THAT(IsNotNull(MethodDesc, TEXT("FUAFIKRigRetargetMethodDesc is registered")));
		ASSERT_THAT(IsTrue(MethodDesc->IsChildOf(FUAFRetargetMethodDesc::StaticStruct()), TEXT("It is a Use External Pose Retarget Method option (derives from FUAFRetargetMethodDesc)")));

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		ASSERT_THAT(IsTrue(PropertyEditorModule.IsCustomizedStruct(MethodDesc, FCustomPropertyTypeLayoutMap()), TEXT("IKRigUAF::StartupModule registered the retarget method details customization")));
	}

#if UAF_COVERAGE_KNOWN_BUGS
	// KNOWN BUG (muted while investigated): this test leaks its game world. Every UAF component running a Control Rig node keeps a
	// URigVMWorldTransformDataSource that FUAFMeshTransformComponent::GetWorldTransformDataSource (UAFMeshTransformComponent.cpp) creates
	// with NewObject from the worker-thread rig evaluation (UAFControlRigUtils.cpp) and never clears EInternalObjectFlags::Async on, so GC
	// treats it as a root: data source -> UAFComponent -> CachedSkeletalMeshComponent -> Actor -> Level -> World stays alive after
	// FEvalWorld::Teardown, and the editor offers to save /Temp/Untitled_N on exit. Repro: run this test, then OBJ REFS on the world.
	// CovID: G4-008 - A same-named System variable is NOT auto-picked up by a Control Rig node's pin; binding the pin is required
	TEST_METHOD(SameNamedSystemVariableIsNotAutoBound)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::ControlRig;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		const FName AlphaName(TEXT("Alpha"));
		const TStrongObjectPtr<UControlRigRuntimeAsset> RigAsset = MakeRigAsset({ MakeVariable(AlphaName, RigVMTypeUtils::FloatType) });
		ASSERT_THAT(IsNotNull(RigAsset.Get(), TEXT("Rig asset created")));

		auto MakeTree = [&RigAsset, AlphaName](UUAFSystem* InSystem, bool bBindPin) -> TInstancedStruct<FUAFAnimNodeDesc>
		{
			UAFTestsUtilities::AddVariable(InSystem, FAnimNextParamType::GetType<float>(), TEXT("Alpha"), TEXT("0.7"));

			TInstancedStruct<FUAFAnimNodeDesc> Tree;
			FUAFControlRigDesc& Desc = Tree.InitializeAs<FUAFControlRigDesc>();
			Desc.SetControlRigReference(FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(RigAsset.Get())));
			FInstancedPropertyBag* Bindings = GetInputBindings(Desc);
			ensureMsgf(Bindings != nullptr, TEXT("UAFControlRigDesc has no reflected InputBindings"));
			if (bBindPin && Bindings != nullptr)
			{
				TValueOrError<FBindableFloat*, EPropertyBagResult> Pin = Bindings->GetValueStruct<FBindableFloat>(AlphaName);
				if (Pin.HasValue())
				{
					FUAFPropertyBinding Binding;
					Binding.SourceType = EUAFBindingSourceType::Variable;
					Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("Alpha"), InSystem);
					Pin.GetValue()->SetBinding(MoveTemp(Binding));
					Desc.Refresh();
				}
			}
			return Tree;
		};

		UUAFSystem* UnboundSystem = nullptr;
		ASSERT_THAT(AreEqual(FString(), BuildRunAnimNodeSystem([&MakeTree](UUAFSystem* InSystem) { return MakeTree(InSystem, false); }, UnboundSystem)));
		UUAFSystem* BoundSystem = nullptr;
		ASSERT_THAT(AreEqual(FString(), BuildRunAnimNodeSystem([&MakeTree](UUAFSystem* InSystem) { return MakeTree(InSystem, true); }, BoundSystem)));
		TStrongObjectPtr<UUAFSystem> KeepUnbound(UnboundSystem);
		TStrongObjectPtr<UUAFSystem> KeepBound(BoundSystem);

		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovCRNoAutoBind"))));
		const FAnimatedActor Unbound = EvalWorld.SpawnSystem(Mesh, UnboundSystem);
		const FAnimatedActor Bound = EvalWorld.SpawnSystem(Mesh, BoundSystem);
		ASSERT_THAT(IsNotNull(Unbound.UAF));
		ASSERT_THAT(IsNotNull(Bound.UAF));
		EvalWorld.Tick(3, UE::UAF::Coverage::DefaultTickDelta);

		const TOptional<float> UnboundAlpha = ReadRigFloat(FindControlRigOuteredTo(Unbound.UAF), AlphaName);
		const TOptional<float> BoundAlpha = ReadRigFloat(FindControlRigOuteredTo(Bound.UAF), AlphaName);
		ASSERT_THAT(IsTrue(UnboundAlpha.IsSet(), TEXT("The unbound system instanced the rig")));
		ASSERT_THAT(IsTrue(BoundAlpha.IsSet(), TEXT("The bound system instanced the rig")));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UnboundAlpha.GetValue(), 0.0f), FString::Printf(TEXT("Without a pin binding the rig keeps its pin default 0 (no same-name auto-binding), got %f"), UnboundAlpha.GetValue())));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(BoundAlpha.GetValue(), 0.7f, 1.0e-4f), FString::Printf(TEXT("Binding the pin to the System variable delivers 0.7, got %f"), BoundAlpha.GetValue())));
	}
#endif // UAF_COVERAGE_KNOWN_BUGS
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
