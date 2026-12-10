// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextVariablesTest.h"
#include "CoreMinimal.h"
#include "AnimNextTest.h"
#include "ScopedTransaction.h"
#include "AnimNextSharedVariableNode.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorUtils.h"
#include "Variables/UAFInputVariableReference.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Workspace/AnimNextWorkspaceFactory.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Module/SystemReference.h"
#include "Module/UAFSystemAssetData.h"
#include "UObject/ReferenceChainSearch.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "UncookedOnlyUtils.h"
#include "Algo/Compare.h"
#include "Misc/AutomationTest.h"
#include "Param/ParamType.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Async/ParallelFor.h"
#include "Component/AnimNextComponent.h"
#include "Entries/AnimNextEventGraphEntry.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Factories/Factory.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Variables/AnimNextUniversalObjectLocatorBindingData.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Module/AnimNextModuleInstance.h"
#include "Script/UAFRigVMComponent.h"

// AnimNext Parameters Tests

#include "Factory/UAFSystemFactoryParams.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextVariablesTest)

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::UAF::Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableTypesTest, "Animation.AnimNext.VariableTypes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVariableTypesTest::RunTest(const FString& InParameters)
{
	// None is invalid
	FAnimNextParamType ParameterTypeValueNone(FAnimNextParamType::EValueType::None); 
	AddErrorIfFalse(!ParameterTypeValueNone.IsValid(), TEXT("Parameter type None is valid."));

	// None is invalid for all containers
	for(uint8 ContainerType = (uint8)FAnimNextParamType::EContainerType::None; ContainerType <= (uint8)FAnimNextParamType::EContainerType::Array; ++ContainerType)
	{
		FAnimNextParamType ParameterTypeValueContainerNone(FAnimNextParamType::EValueType::None, (FAnimNextParamType::EContainerType)ContainerType); 
		AddErrorIfFalse(!ParameterTypeValueContainerNone.IsValid(), FString::Printf(TEXT("Parameter type None, container type %d is valid."), ContainerType));
	}

	// Null object types
	for(uint8 ObjectValueType = (uint8)FAnimNextParamType::EValueType::Enum; ObjectValueType <= (uint8)FAnimNextParamType::EValueType::SoftClass; ++ObjectValueType)
	{
		for(uint8 ContainerType = (uint8)FAnimNextParamType::EContainerType::None; ContainerType <= (uint8)FAnimNextParamType::EContainerType::Array; ++ContainerType)
		{
			FAnimNextParamType ParameterTypeNullObject((FAnimNextParamType::EValueType)ObjectValueType, (FAnimNextParamType::EContainerType)ContainerType, nullptr); 
			AddErrorIfFalse(!ParameterTypeNullObject.IsValid(), FString::Printf(TEXT("Parameter type %d, container type %d with null object is valid."), ObjectValueType, ContainerType));
		}
	}

	// Non object types
	for(uint8 ValueType = (uint8)FAnimNextParamType::EValueType::Bool; ValueType < (uint8)FAnimNextParamType::EValueType::Enum; ++ValueType)
	{
		for(uint8 ContainerType = (uint8)FAnimNextParamType::EContainerType::None; ContainerType <= (uint8)FAnimNextParamType::EContainerType::Array; ++ContainerType)
		{
			FAnimNextParamType TestValueContainerParameterType((FAnimNextParamType::EValueType)ValueType, (FAnimNextParamType::EContainerType)ContainerType);
			AddErrorIfFalse(TestValueContainerParameterType.IsValid(), FString::Printf(TEXT("Parameter type %d, container type %d is invalid."), ValueType, ContainerType));
		}
	}

	UObject* ExampleValidObjects[(uint8)FAnimNextParamType::EValueType::SoftClass + 1] =
	{
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		FindObjectChecked<UEnum>(nullptr, TEXT("/Script/StructUtils.EPropertyBagPropertyType")),
		FAnimNextParamType::StaticStruct(),
		UObject::StaticClass(),
		UObject::StaticClass(),
		UObject::StaticClass(),
		UObject::StaticClass()
	};

	// Non-null valid object types
	for(uint8 ObjectValueType = (uint8)FAnimNextParamType::EValueType::Enum; ObjectValueType <= (uint8)FAnimNextParamType::EValueType::SoftClass; ++ObjectValueType)
	{
		for(uint8 ContainerType = (uint8)FAnimNextParamType::EContainerType::None; ContainerType <= (uint8)FAnimNextParamType::EContainerType::Array; ++ContainerType)
		{
			FAnimNextParamType TestValueContainerParameterType((FAnimNextParamType::EValueType)ObjectValueType, (FAnimNextParamType::EContainerType)ContainerType, ExampleValidObjects[ObjectValueType]);
			AddErrorIfFalse(TestValueContainerParameterType.IsValid(), FString::Printf(TEXT("Object parameter type %d, container type %d is invalid."), ObjectValueType, ContainerType));
		}
	}

	UObject* ExampleInvalidObjects[(uint8)FAnimNextParamType::EValueType::SoftClass + 1] =
	{
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
		FAnimNextParamType::StaticStruct(),
		FindObjectChecked<UEnum>(nullptr, TEXT("/Script/StructUtils.EPropertyBagPropertyType")),
		FAnimNextParamType::StaticStruct(),
		FAnimNextParamType::StaticStruct(),
		FAnimNextParamType::StaticStruct(),
		FAnimNextParamType::StaticStruct()
	};

	// Non-null invalid object types
	for(uint8 ObjectValueType = (uint8)FAnimNextParamType::EValueType::Enum; ObjectValueType <= (uint8)FAnimNextParamType::EValueType::SoftClass; ++ObjectValueType)
	{
		for(uint8 ContainerType = (uint8)FAnimNextParamType::EContainerType::None; ContainerType <= (uint8)FAnimNextParamType::EContainerType::Array; ++ContainerType)
		{
			FAnimNextParamType TestValueContainerParameterType((FAnimNextParamType::EValueType)ObjectValueType, (FAnimNextParamType::EContainerType)ContainerType, ExampleInvalidObjects[ObjectValueType]);
			AddErrorIfFalse(!TestValueContainerParameterType.IsValid(), FString::Printf(TEXT("Object parameter type %d, container type %d is valid."), ObjectValueType, ContainerType));
		}
	}

	// Check type inference
	AddErrorIfFalse(FAnimNextParamType::GetType<bool>().IsValid(), TEXT("bool parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<uint8>().IsValid(), TEXT("uint8 parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<int32>().IsValid(), TEXT("int32 parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<int64>().IsValid(), TEXT("int64 parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<float>().IsValid(), TEXT("float parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<double>().IsValid(), TEXT("double parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<FName>().IsValid(), TEXT("FName parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<FString>().IsValid(), TEXT("FString parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<EPropertyBagContainerType>().IsValid(), TEXT("Enum parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<FAnimNextParamType>().IsValid(), TEXT("Struct parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<FVector>().IsValid(), TEXT("Struct parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<FTransform>().IsValid(), TEXT("Struct parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<FQuat>().IsValid(), TEXT("Struct parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<UObject*>().IsValid(), TEXT("UObject parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TObjectPtr<UObject>>().IsValid(), TEXT("TObjectPtr<UObject> parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<UClass*>().IsValid(), TEXT("UClass parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TSubclassOf<UObject>>().IsValid(), TEXT("TSubclassOf<UObject> parameter is invalid."));

	// TODO: Soft obj/class ptrs not supported yet in RigVM
//	AddErrorIfFalse(FAnimNextParamType::GetType<TSoftObjectPtr<UObject>>().IsValid(), TEXT("TSoftObjectPtr<UObject> parameter is invalid."));
//	AddErrorIfFalse(FAnimNextParamType::GetType<TSoftClassPtr<UObject>>().IsValid(), TEXT("TSoftClassPtr<UObject> parameter is invalid."));

	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<bool>>().IsValid(), TEXT("bool array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<uint8>>().IsValid(), TEXT("uint8 array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<int32>>().IsValid(), TEXT("int32 array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<int64>>().IsValid(), TEXT("int64 array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<float>>().IsValid(), TEXT("float array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<double>>().IsValid(), TEXT("double array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<FName>>().IsValid(), TEXT("FName array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<FString>>().IsValid(), TEXT("FString array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<EPropertyBagContainerType>>().IsValid(), TEXT("Enum array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<FAnimNextParamType>>().IsValid(), TEXT("Struct array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<FVector>>().IsValid(), TEXT("Struct array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<FTransform>>().IsValid(), TEXT("Struct array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<FQuat>>().IsValid(), TEXT("Struct array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<UObject*>>().IsValid(), TEXT("UObject array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<TObjectPtr<UObject>>>().IsValid(), TEXT("TObjectPtr<UObject> array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<UClass*>>().IsValid(), TEXT("UClass array parameter is invalid."));
	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<TSubclassOf<UObject>>>().IsValid(), TEXT("TSubclassOf<UObject> array parameter is invalid."));

	// TODO: Soft obj/class ptrs not supported yet in RigVM
//	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<TSoftObjectPtr<UObject>>>().IsValid(), TEXT("TSoftObjectPtr<UObject> array parameter is invalid."));
//	AddErrorIfFalse(FAnimNextParamType::GetType<TArray<TSoftClassPtr<UObject>>>().IsValid(), TEXT("TSoftClassPtr<UObject> array parameter is invalid."));

	// Check type from property
	#define TEST_ANIMNEXT_PROPERTY(Type, Property) AddErrorIfFalse(FAnimNextParamType::FromProperty(FAnimNextParamTypeTestStruct::StaticStruct()->FindPropertyByName(#Property)) == FAnimNextParamType::GetType<Type>(), #Type " param type is invalid")
	#define TEST_ANIMNEXT_PROPERTY_ARRAY(Type, Property) AddErrorIfFalse(FAnimNextParamType::FromProperty(FAnimNextParamTypeTestStruct::StaticStruct()->FindPropertyByName(#Property"Array")) == FAnimNextParamType::GetType<TArray<Type>>(), #Type " array param type is invalid")

	TEST_ANIMNEXT_PROPERTY(bool, bBool);
	TEST_ANIMNEXT_PROPERTY(uint8, Uint8);
	TEST_ANIMNEXT_PROPERTY(int32, Int32);
	TEST_ANIMNEXT_PROPERTY(int64, Int64);
	TEST_ANIMNEXT_PROPERTY(float, Float);
	TEST_ANIMNEXT_PROPERTY(double, Double);
	TEST_ANIMNEXT_PROPERTY(FName, Name);
	TEST_ANIMNEXT_PROPERTY(FString, String);
	TEST_ANIMNEXT_PROPERTY(EPropertyBagContainerType, Enum);
	TEST_ANIMNEXT_PROPERTY(FAnimNextParamType, Struct);
	TEST_ANIMNEXT_PROPERTY(FVector, Vector);
	TEST_ANIMNEXT_PROPERTY(FTransform, Transform);
	TEST_ANIMNEXT_PROPERTY(TObjectPtr<UObject>, Object);
	TEST_ANIMNEXT_PROPERTY(TObjectPtr<UClass>, Class);
	TEST_ANIMNEXT_PROPERTY(TSubclassOf<UObject>, SubclassOf);
	// TODO: Soft obj/class ptrs not supported yet in RigVM
//	TEST_ANIMNEXT_PROPERTY(TSoftObjectPtr<UObject>, SoftObjectPtr);
//	TEST_ANIMNEXT_PROPERTY(TSoftClassPtr<UObject>, SoftClassPtr);

	TEST_ANIMNEXT_PROPERTY_ARRAY(bool, Bool);
	TEST_ANIMNEXT_PROPERTY_ARRAY(uint8, Uint8);
	TEST_ANIMNEXT_PROPERTY_ARRAY(int32, Int32);
	TEST_ANIMNEXT_PROPERTY_ARRAY(int64, Int64);
	TEST_ANIMNEXT_PROPERTY_ARRAY(float, Float);
	TEST_ANIMNEXT_PROPERTY_ARRAY(double, Double);
	TEST_ANIMNEXT_PROPERTY_ARRAY(FName, Name);
	TEST_ANIMNEXT_PROPERTY_ARRAY(FString, String);
	TEST_ANIMNEXT_PROPERTY_ARRAY(EPropertyBagContainerType, Enum);
	TEST_ANIMNEXT_PROPERTY_ARRAY(FAnimNextParamType, Struct);
	TEST_ANIMNEXT_PROPERTY_ARRAY(FVector, Vector);
	TEST_ANIMNEXT_PROPERTY_ARRAY(FTransform, Transform);
	TEST_ANIMNEXT_PROPERTY_ARRAY(TObjectPtr<UObject>, Object);
	TEST_ANIMNEXT_PROPERTY_ARRAY(TObjectPtr<UClass>, Class);
	TEST_ANIMNEXT_PROPERTY_ARRAY(TSubclassOf<UObject>, SubclassOf);
	// TODO: Soft obj/class ptrs not supported yet in RigVM
//	TEST_ANIMNEXT_PROPERTY_ARRAY(TSoftObjectPtr<UObject>, SoftObjectPtr);
//	TEST_ANIMNEXT_PROPERTY_ARRAY(TSoftClassPtr<UObject>, SoftClassPtr);

	#undef TEST_ANIMNEXT_PROPERTY
	#undef TEST_ANIMNEXT_PROPERTY_ARRAY

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables, "Animation.AnimNext.Variables.Variables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVariables::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFRigVMAsset* Asset = CastChecked<UUAFRigVMAsset>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables -> Asset has no editor data.");

	// Add variables
	UAnimNextVariableEntry* OperandAEntry = EditorData->AddVariable(TEXT("A"), FAnimNextParamType::GetType<int32>(), TEXT("1"));
	UE_RETURN_ON_ERROR(OperandAEntry != nullptr, TEXT("Could not create new variable in graph."));
	UAnimNextVariableEntry* OperandBEntry = EditorData->AddVariable(TEXT("B"), FAnimNextParamType::GetType<int32>(), TEXT("2"));
	UE_RETURN_ON_ERROR(OperandBEntry != nullptr, TEXT("Could not create new variable in graph."));
	UAnimNextVariableEntry* ResultEntry = EditorData->AddVariable(TEXT("Result"), FAnimNextParamType::GetType<int32>(), TEXT("12"));
	UE_RETURN_ON_ERROR(ResultEntry != nullptr, TEXT("Could not create new variable in graph."));

	// Get event graph
	UAnimNextEventGraphEntry* EventGraph = Cast<UAnimNextEventGraphEntry>(EditorData->FindEntry(UUAFSystem_EditorData::DefaultEventGraphName));
	URigVMGraph* RigVMGraph = nullptr;
	URigVMNode* PrePhysicsEventNode = nullptr;
	
	if(EventGraph == nullptr)
	{
		EventGraph = EditorData->AddEventGraph(UUAFSystem_EditorData::DefaultEventGraphName, FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		UE_RETURN_ON_ERROR(EventGraph != nullptr, TEXT("Could not create new event graph in asset."));

		RigVMGraph = EventGraph->GetRigVMGraph();
		UE_RETURN_ON_ERROR(RigVMGraph->GetNodes().Num() == 1, TEXT("Unexpected number of nodes in new event graph.")); // PrePhysics

		PrePhysicsEventNode = RigVMGraph->GetNodes()[0];
		UE_RETURN_ON_ERROR(PrePhysicsEventNode->GetEventName() == "PrePhysics", TEXT("Failed to find PrePhysics event node."));
	}
	else
	{
		RigVMGraph = EventGraph->GetRigVMGraph();
		UE_RETURN_ON_ERROR(RigVMGraph->GetNodes().Num() == 2, TEXT("Unexpected number of nodes in new event graph."));  // Initialize & PrePhysics

		PrePhysicsEventNode = RigVMGraph->GetNodes()[1];
		UE_RETURN_ON_ERROR(PrePhysicsEventNode->GetEventName() == "PrePhysics", TEXT("Failed to find PrePhysics event node."));
	}
	
	check(PrePhysicsEventNode);
	URigVMPin* ExecutePin = PrePhysicsEventNode->FindPin("ExecuteContext");
	UE_RETURN_ON_ERROR(ExecutePin != nullptr, TEXT("Could find initial execute pin."));

	URigVMController* Controller = EditorData->GetController(EventGraph->GetRigVMGraph());

	URigVMVariableNode* VariableANode = Controller->AddVariableNode("A", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(VariableANode != nullptr, TEXT("Could not add get variable node."));
	URigVMVariableNode* VariableBNode = Controller->AddVariableNode("B", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(VariableBNode != nullptr, TEXT("Could not add get variable node."));
	URigVMVariableNode* SetResultNode = Controller->AddVariableNode("Result", RigVMTypeUtils::Int32Type, nullptr, false, TEXT(""));
	UE_RETURN_ON_ERROR(SetResultNode != nullptr, TEXT("Could not add set variable node."));

	URigVMUnitNode* TestOpUnitNode = Controller->AddUnitNode(FAnimNextTests_TestOperation::StaticStruct());
	bool bLinkAAdded = Controller->AddLink(VariableANode->FindPin("Value"), TestOpUnitNode->FindPin("A"));
	UE_RETURN_ON_ERROR(bLinkAAdded, TEXT("Could not link variable node."));
	bool bLinkBAdded = Controller->AddLink(VariableBNode->FindPin("Value"), TestOpUnitNode->FindPin("B"));
	UE_RETURN_ON_ERROR(bLinkBAdded, TEXT("Could not link variable node."));
	bool bLinkResultAdded = Controller->AddLink(TestOpUnitNode->FindPin("Result"), SetResultNode->FindPin("Value"));
	UE_RETURN_ON_ERROR(bLinkResultAdded, TEXT("Could not link variable node."));

	bool bLinkExec1Added = Controller->AddLink(PrePhysicsEventNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), TestOpUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec1Added, TEXT("Could not link variable node exec."));

	bool bLinkExec2Added = Controller->AddLink(TestOpUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), SetResultNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec2Added, TEXT("Could not link variable node exec."));

	URigVMUnitNode* PrintResultUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkExec3Added = Controller->AddLink(SetResultNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintResultUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec3Added, TEXT("Could not link variable node exec."));

	URigVMVariableNode* GetResultNode = Controller->AddVariableNode("Result", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(GetResultNode != nullptr, TEXT("Could not add get variable node."));
	bool bLinkResult2Added = Controller->AddLink(GetResultNode->FindPin("Value"), PrintResultUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkResult2Added, TEXT("Could not link variable node."));

	TArray<FString> Messages;
	FRigVMRuntimeSettings RuntimeSettings;
	RuntimeSettings.SetLogFunction([&Messages](const FRigVMLogSettings& InLogSettings, const FRigVMExecuteContext* InContext, const FString& Message)
	{
		Messages.Add(Message);
	});
	Asset->GetRigVMExtendedExecuteContext().SetRuntimeSettings(RuntimeSettings);

	Asset->GetVM()->ExecuteVM(Asset->GetRigVMExtendedExecuteContext(), FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);

	UE_RETURN_ON_ERROR(Messages.Num() == 1, TEXT("unexpected number of messages"));
	UE_RETURN_ON_ERROR(Messages[0] == TEXT("Result = 3"), TEXT("unexpected result message"));
	
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_UOLBindings, "Animation.AnimNext.Variables.UOLBindings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVariables_UOLBindings::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables_UOLBindings -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables_UOLBindings -> Asset has no editor data.");

	UniversalObjectLocator::FParseStringParams ParseStringParams;
	ParseStringParams.Flags |= UniversalObjectLocator::EParseStringFlags::ErrorMessaging;

	// Add variables
	UAnimNextVariableEntry* PropertyEntry = EditorData->AddVariable(TEXT("Property"), FAnimNextParamType::GetType<int32>(), TEXT("1"));
	UE_RETURN_ON_ERROR(PropertyEntry != nullptr, TEXT("Could not create new variable in graph."));
	PropertyEntry->SetVariableScope(EUAFVariableScope::Input); // bindings are only allowed on Input variables
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> BindingA = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingDataA = BindingA.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingDataA.Type = FAnimNextUniversalObjectLocatorBindingType::Property;
	BindingDataA.Property = UAnimNextTestFuncLib::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UAnimNextTestFuncLib, ValueA));
	UE_RETURN_ON_ERROR(BindingDataA.Property != nullptr, TEXT("Could not find property."));
	UE::UniversalObjectLocator::FParseStringResult ResultA = BindingDataA.Locator.TryParseString(TEXT("uobj://animobjfunc?&payload0=/Script/UAFTestSuite.AnimNextTestFuncLib:GetObj"), ParseStringParams);
	UE_RETURN_ON_ERROR(ResultA.bSuccess, TEXT("Could not parse UOL."));
	PropertyEntry->SetBinding(MoveTemp(BindingA));

	UAnimNextVariableEntry* ObjectAccessorEntry = EditorData->AddVariable(TEXT("ObjectAccessor"), FAnimNextParamType::GetType<int32>(), TEXT("2"));
	UE_RETURN_ON_ERROR(ObjectAccessorEntry != nullptr, TEXT("Could not create new variable in graph."));
	ObjectAccessorEntry->SetVariableScope(EUAFVariableScope::Input);
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> BindingB = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingDataB = BindingB.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingDataB.Type = FAnimNextUniversalObjectLocatorBindingType::Function;
	BindingDataB.Function = UAnimNextTestFuncLib::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UAnimNextTestFuncLib, GetValueB));
	UE_RETURN_ON_ERROR(BindingDataB.Function != nullptr, TEXT("Could not find function."));
	UE::UniversalObjectLocator::FParseStringResult ResultB = BindingDataB.Locator.TryParseString(TEXT("uobj://animobjfunc?&payload0=/Script/UAFTestSuite.AnimNextTestFuncLib:GetObj"), ParseStringParams);
	UE_RETURN_ON_ERROR(ResultB.bSuccess, TEXT("Could not parse UOL."));
	ObjectAccessorEntry->SetBinding(MoveTemp(BindingB));

	UAnimNextVariableEntry* HoistedAccessorEntry = EditorData->AddVariable(TEXT("HoistedAccessor"), FAnimNextParamType::GetType<int32>(), TEXT("12"));
	UE_RETURN_ON_ERROR(HoistedAccessorEntry != nullptr, TEXT("Could not create new variable in graph."));
	HoistedAccessorEntry->SetVariableScope(EUAFVariableScope::Input);
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> BindingC = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingDataC = BindingC.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingDataC.Type = FAnimNextUniversalObjectLocatorBindingType::HoistedFunction;
	BindingDataC.Function = UAnimNextTestFuncLib::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UAnimNextTestFuncLib, GetValueC));
	UE_RETURN_ON_ERROR(BindingDataC.Function != nullptr, TEXT("Could not find function."));
	UE::UniversalObjectLocator::FParseStringResult ResultC = BindingDataC.Locator.TryParseString(TEXT("uobj://animobjfunc?&payload0=/Script/UAFTestSuite.AnimNextTestFuncLib:GetObj"), ParseStringParams);
	UE_RETURN_ON_ERROR(ResultC.bSuccess, TEXT("Could not parse UOL."));
	HoistedAccessorEntry->SetBinding(MoveTemp(BindingC));

	// Get event graph
	UAnimNextEventGraphEntry* EventGraph = Cast<UAnimNextEventGraphEntry>(EditorData->FindEntry(UUAFSystem_EditorData::DefaultEventGraphName));
	URigVMGraph* RigVMGraph = nullptr;
	URigVMNode* PrePhysicsEventNode = nullptr;
	
	if(EventGraph == nullptr)
	{
		EventGraph = EditorData->AddEventGraph(UUAFSystem_EditorData::DefaultEventGraphName, FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		UE_RETURN_ON_ERROR(EventGraph != nullptr, TEXT("Could not create new event graph in asset."));

		RigVMGraph = EventGraph->GetRigVMGraph();
		UE_RETURN_ON_ERROR(RigVMGraph->GetNodes().Num() == 1, TEXT("Unexpected number of nodes in new event graph.")); // PrePhysics

		PrePhysicsEventNode = RigVMGraph->GetNodes()[0];
		UE_RETURN_ON_ERROR(PrePhysicsEventNode->GetEventName() == "PrePhysics", TEXT("Failed to find PrePhysics event node."));
	}
	else
	{
		RigVMGraph = EventGraph->GetRigVMGraph();
		UE_RETURN_ON_ERROR(RigVMGraph->GetNodes().Num() == 2, TEXT("Unexpected number of nodes in new event graph."));  // Initialize & PrePhysics

		PrePhysicsEventNode = RigVMGraph->GetNodes()[1];
		UE_RETURN_ON_ERROR(PrePhysicsEventNode->GetEventName() == "PrePhysics", TEXT("Failed to find PrePhysics event node."));
	}
	
	check(PrePhysicsEventNode);
	URigVMPin* ExecutePin = PrePhysicsEventNode->FindPin("ExecuteContext");
	UE_RETURN_ON_ERROR(ExecutePin != nullptr, TEXT("Could find initial execute pin."));

	URigVMController* Controller = EditorData->GetController(EventGraph->GetRigVMGraph());

	URigVMVariableNode* PropertyEntryNode = Controller->AddVariableNode("Property", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(PropertyEntryNode != nullptr, TEXT("Could not add get variable node."));
	URigVMVariableNode* ObjectAccessorEntryNode = Controller->AddVariableNode("ObjectAccessor", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(ObjectAccessorEntryNode != nullptr, TEXT("Could not add get variable node."));
	URigVMVariableNode* HoistedAccessorEntryNode = Controller->AddVariableNode("HoistedAccessor", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(HoistedAccessorEntryNode != nullptr, TEXT("Could not add get variable node."));

	URigVMUnitNode* PrintPropertyUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkAAdded = Controller->AddLink(PropertyEntryNode->FindPin("Value"), PrintPropertyUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkAAdded, TEXT("Could not link variable node."));

	bool bLinkExec1Added = Controller->AddLink(PrePhysicsEventNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintPropertyUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec1Added, TEXT("Could not link variable node exec."));
	
	URigVMUnitNode* PrintObjectAccessorUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkBAdded = Controller->AddLink(ObjectAccessorEntryNode->FindPin("Value"), PrintObjectAccessorUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkBAdded, TEXT("Could not link variable node."));
	
	bool bLinkExec2Added = Controller->AddLink(PrintPropertyUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintObjectAccessorUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec2Added, TEXT("Could not link variable node exec."));

	URigVMUnitNode* PrintHoistedAccessorUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkCAdded = Controller->AddLink(HoistedAccessorEntryNode->FindPin("Value"), PrintHoistedAccessorUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkCAdded, TEXT("Could not link variable node."));

	bool bLinkExec3Added = Controller->AddLink(PrintObjectAccessorUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintHoistedAccessorUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec3Added, TEXT("Could not link variable node exec."));

	TArray<FString> Messages;
	FRigVMRuntimeSettings RuntimeSettings;
	RuntimeSettings.SetLogFunction([&Messages](const FRigVMLogSettings& InLogSettings, const FRigVMExecuteContext* InContext, const FString& Message)
	{
		Messages.Add(Message);
	});
	Asset->GetRigVMExtendedExecuteContext().SetRuntimeSettings(RuntimeSettings);

	FAnimNextModuleInstance Instance(Asset, NewObject<UUAFComponent>(), EAnimNextModuleInitMethod::None);
	Instance.InputVariableContext = UE::UAF::FUAFInputVariableContext::Create();
	Instance.Initialize(FUAFSystemFactoryParams());
	FUAFRigVMComponent& RigVMComponent = Instance.GetOrAddComponent<FUAFRigVMComponent>();

	// Execute bindings to fetch data
	RigVMComponent.CallEventByName(FAnimNextModuleContextData(Instance, FRigUnit_AnimNextExecuteBindings_GT::EventName, 0.0f));

	// Run PrePhysics event to print messages
	RigVMComponent.CallEventByName(FAnimNextModuleContextData(Instance, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.0f));

	UE_RETURN_ON_ERROR(Messages.Num() == 3, TEXT("unexpected number of messages"));
	UE_RETURN_ON_ERROR(Messages[0] == TEXT("Result = 23"), TEXT("unexpected result message"));
	UE_RETURN_ON_ERROR(Messages[1] == TEXT("Result = 42"), TEXT("unexpected result message"));
	UE_RETURN_ON_ERROR(Messages[2] == TEXT("Result = 12345"), TEXT("unexpected result message"));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_UOLBindingsFailureFallback, "Animation.AnimNext.Variables.UOLBindingsFailureFallback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Mirrors FVariables_UOLBindings, but the UOL is wired to a function that returns nullptr.
// On UOL failure the variable's authored default must be preserved (UE-378262).
bool FVariables_UOLBindingsFailureFallback::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables_UOLBindingsFailureFallback -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables_UOLBindingsFailureFallback -> Asset has no editor data.");

	UniversalObjectLocator::FParseStringParams ParseStringParams;
	ParseStringParams.Flags |= UniversalObjectLocator::EParseStringFlags::ErrorMessaging;

	// All bindings target GetObjNull, which always returns nullptr — driving the UOL-failure path.
	const FString NullUOLString = TEXT("uobj://animobjfunc?&payload0=/Script/UAFTestSuite.AnimNextTestFuncLib:GetObjNull");

	// Authored defaults (7, 8, 9) are deliberately distinct from any value the success-path test func lib would
	// produce, so a "did the UOL chain clobber the slot" failure is unambiguous.
	UAnimNextVariableEntry* PropertyEntry = EditorData->AddVariable(TEXT("Property"), FAnimNextParamType::GetType<int32>(), TEXT("7"));
	UE_RETURN_ON_ERROR(PropertyEntry != nullptr, TEXT("Could not create new variable in graph."));
	PropertyEntry->SetVariableScope(EUAFVariableScope::Input); // bindings are only allowed on Input variables
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> BindingA = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingDataA = BindingA.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingDataA.Type = FAnimNextUniversalObjectLocatorBindingType::Property;
	BindingDataA.Property = UAnimNextTestFuncLib::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UAnimNextTestFuncLib, ValueA));
	UE_RETURN_ON_ERROR(BindingDataA.Property != nullptr, TEXT("Could not find property."));
	UE::UniversalObjectLocator::FParseStringResult ResultA = BindingDataA.Locator.TryParseString(NullUOLString, ParseStringParams);
	UE_RETURN_ON_ERROR(ResultA.bSuccess, TEXT("Could not parse UOL."));
	PropertyEntry->SetBinding(MoveTemp(BindingA));

	UAnimNextVariableEntry* ObjectAccessorEntry = EditorData->AddVariable(TEXT("ObjectAccessor"), FAnimNextParamType::GetType<int32>(), TEXT("8"));
	UE_RETURN_ON_ERROR(ObjectAccessorEntry != nullptr, TEXT("Could not create new variable in graph."));
	ObjectAccessorEntry->SetVariableScope(EUAFVariableScope::Input);
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> BindingB = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingDataB = BindingB.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingDataB.Type = FAnimNextUniversalObjectLocatorBindingType::Function;
	BindingDataB.Function = UAnimNextTestFuncLib::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UAnimNextTestFuncLib, GetValueB));
	UE_RETURN_ON_ERROR(BindingDataB.Function != nullptr, TEXT("Could not find function."));
	UE::UniversalObjectLocator::FParseStringResult ResultB = BindingDataB.Locator.TryParseString(NullUOLString, ParseStringParams);
	UE_RETURN_ON_ERROR(ResultB.bSuccess, TEXT("Could not parse UOL."));
	ObjectAccessorEntry->SetBinding(MoveTemp(BindingB));

	UAnimNextVariableEntry* HoistedAccessorEntry = EditorData->AddVariable(TEXT("HoistedAccessor"), FAnimNextParamType::GetType<int32>(), TEXT("9"));
	UE_RETURN_ON_ERROR(HoistedAccessorEntry != nullptr, TEXT("Could not create new variable in graph."));
	HoistedAccessorEntry->SetVariableScope(EUAFVariableScope::Input);
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> BindingC = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingDataC = BindingC.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingDataC.Type = FAnimNextUniversalObjectLocatorBindingType::HoistedFunction;
	BindingDataC.Function = UAnimNextTestFuncLib::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UAnimNextTestFuncLib, GetValueC));
	UE_RETURN_ON_ERROR(BindingDataC.Function != nullptr, TEXT("Could not find function."));
	UE::UniversalObjectLocator::FParseStringResult ResultC = BindingDataC.Locator.TryParseString(NullUOLString, ParseStringParams);
	UE_RETURN_ON_ERROR(ResultC.bSuccess, TEXT("Could not parse UOL."));
	HoistedAccessorEntry->SetBinding(MoveTemp(BindingC));

	// Build a PrePhysics print graph that reads each variable into FAnimNextTests_PrintResult so we can
	// inspect post-bindings values via the captured log lines.
	UAnimNextEventGraphEntry* EventGraph = Cast<UAnimNextEventGraphEntry>(EditorData->FindEntry(UUAFSystem_EditorData::DefaultEventGraphName));
	URigVMGraph* RigVMGraph = nullptr;
	URigVMNode* PrePhysicsEventNode = nullptr;

	if(EventGraph == nullptr)
	{
		EventGraph = EditorData->AddEventGraph(UUAFSystem_EditorData::DefaultEventGraphName, FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		UE_RETURN_ON_ERROR(EventGraph != nullptr, TEXT("Could not create new event graph in asset."));

		RigVMGraph = EventGraph->GetRigVMGraph();
		UE_RETURN_ON_ERROR(RigVMGraph->GetNodes().Num() == 1, TEXT("Unexpected number of nodes in new event graph."));

		PrePhysicsEventNode = RigVMGraph->GetNodes()[0];
		UE_RETURN_ON_ERROR(PrePhysicsEventNode->GetEventName() == "PrePhysics", TEXT("Failed to find PrePhysics event node."));
	}
	else
	{
		RigVMGraph = EventGraph->GetRigVMGraph();
		UE_RETURN_ON_ERROR(RigVMGraph->GetNodes().Num() == 2, TEXT("Unexpected number of nodes in new event graph."));

		PrePhysicsEventNode = RigVMGraph->GetNodes()[1];
		UE_RETURN_ON_ERROR(PrePhysicsEventNode->GetEventName() == "PrePhysics", TEXT("Failed to find PrePhysics event node."));
	}

	check(PrePhysicsEventNode);
	URigVMPin* ExecutePin = PrePhysicsEventNode->FindPin("ExecuteContext");
	UE_RETURN_ON_ERROR(ExecutePin != nullptr, TEXT("Could not find initial execute pin."));

	URigVMController* Controller = EditorData->GetController(EventGraph->GetRigVMGraph());

	URigVMVariableNode* PropertyEntryNode = Controller->AddVariableNode("Property", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(PropertyEntryNode != nullptr, TEXT("Could not add get variable node."));
	URigVMVariableNode* ObjectAccessorEntryNode = Controller->AddVariableNode("ObjectAccessor", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(ObjectAccessorEntryNode != nullptr, TEXT("Could not add get variable node."));
	URigVMVariableNode* HoistedAccessorEntryNode = Controller->AddVariableNode("HoistedAccessor", RigVMTypeUtils::Int32Type, nullptr, true, TEXT(""));
	UE_RETURN_ON_ERROR(HoistedAccessorEntryNode != nullptr, TEXT("Could not add get variable node."));

	URigVMUnitNode* PrintPropertyUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkAAdded = Controller->AddLink(PropertyEntryNode->FindPin("Value"), PrintPropertyUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkAAdded, TEXT("Could not link variable node."));

	bool bLinkExec1Added = Controller->AddLink(PrePhysicsEventNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintPropertyUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec1Added, TEXT("Could not link variable node exec."));

	URigVMUnitNode* PrintObjectAccessorUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkBAdded = Controller->AddLink(ObjectAccessorEntryNode->FindPin("Value"), PrintObjectAccessorUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkBAdded, TEXT("Could not link variable node."));

	bool bLinkExec2Added = Controller->AddLink(PrintPropertyUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintObjectAccessorUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec2Added, TEXT("Could not link variable node exec."));

	URigVMUnitNode* PrintHoistedAccessorUnitNode = Controller->AddUnitNode(FAnimNextTests_PrintResult::StaticStruct());
	bool bLinkCAdded = Controller->AddLink(HoistedAccessorEntryNode->FindPin("Value"), PrintHoistedAccessorUnitNode->FindPin("Result"));
	UE_RETURN_ON_ERROR(bLinkCAdded, TEXT("Could not link variable node."));

	bool bLinkExec3Added = Controller->AddLink(PrintObjectAccessorUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()), PrintHoistedAccessorUnitNode->FindPin(FRigVMStruct::ExecuteContextName.ToString()));
	UE_RETURN_ON_ERROR(bLinkExec3Added, TEXT("Could not link variable node exec."));

	TArray<FString> Messages;
	FRigVMRuntimeSettings RuntimeSettings;
	RuntimeSettings.SetLogFunction([&Messages](const FRigVMLogSettings& InLogSettings, const FRigVMExecuteContext* InContext, const FString& Message)
	{
		Messages.Add(Message);
	});
	Asset->GetRigVMExtendedExecuteContext().SetRuntimeSettings(RuntimeSettings);

	FAnimNextModuleInstance Instance(Asset, NewObject<UUAFComponent>(), EAnimNextModuleInitMethod::None);
	Instance.InputVariableContext = UE::UAF::FUAFInputVariableContext::Create();
	Instance.Initialize(FUAFSystemFactoryParams());
	FUAFRigVMComponent& RigVMComponent = Instance.GetOrAddComponent<FUAFRigVMComponent>();

	// Drive the bindings event. The UOL resolves to nullptr; each downstream getter dispatcher early-returns
	// without writing the variable's slot. The gate must then skip the VariableSet so the variable
	// retains its authored default; otherwise the VariableSet copies zero-initialized register
	// memory over the slot.
	RigVMComponent.CallEventByName(FAnimNextModuleContextData(Instance, FRigUnit_AnimNextExecuteBindings_GT::EventName, 0.0f));

	RigVMComponent.CallEventByName(FAnimNextModuleContextData(Instance, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.0f));

	UE_RETURN_ON_ERROR(Messages.Num() == 3, TEXT("unexpected number of messages"));
	UE_RETURN_ON_ERROR(Messages[0] == TEXT("Result = 7"), TEXT("Property variable was clobbered when UOL failed; expected authored default 7."));
	UE_RETURN_ON_ERROR(Messages[1] == TEXT("Result = 8"), TEXT("Function variable was clobbered when UOL failed; expected authored default 8."));
	UE_RETURN_ON_ERROR(Messages[2] == TEXT("Result = 9"), TEXT("HoistedFunction variable was clobbered when UOL failed; expected authored default 9."));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_Shared, "Animation.AnimNext.Variables.Shared", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace Private
{
	struct FTestReadWrite
	{
		template<typename Type>
		static bool Test(FAutomationTestBase& Test, FAnimNextModuleInstance& InInstance, const TCHAR* InMemberName, const Type& InValue)
		{
			const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(FName(InMemberName), FAnimNextParamTypeTestStruct::StaticStruct());
			Test.AddErrorIfFalse(Reference.IsValid(), *FString::Printf(TEXT("FVariables_Shared -> Variable reference to %s was invalid."), InMemberName));
			EPropertyBagResult SetResult = InInstance.SetVariable<Type>(Reference, InValue);
			Test.AddErrorIfFalse(SetResult == EPropertyBagResult::Success, *FString::Printf(TEXT("FVariables_Shared -> SetVariable call for %s failed."), InMemberName));
			Type TestValue;
			EPropertyBagResult GetResult = InInstance.GetVariable<Type>(Reference, TestValue);
			Test.AddErrorIfFalse(GetResult == EPropertyBagResult::Success, *FString::Printf(TEXT("FVariables_Shared -> GetVariable call for %s failed."), InMemberName));

			// Specialize comparisons for types that dont have operator==
			if constexpr(std::is_same_v<Type, FTransform>)
			{
				Test.AddErrorIfFalse(TestValue.Equals(InValue), *FString::Printf(TEXT("FVariables_Shared -> Variable value did not match for %s."), InMemberName));
			}
			else if constexpr(std::is_same_v<Type, TArray<FTransform>>)
			{
				Test.AddErrorIfFalse(Algo::Compare(TestValue, InValue, [](const FTransform& A, const FTransform& B){ return A.Equals(B); }), *FString::Printf(TEXT("FVariables_Shared -> Variable value did not match for %s."), InMemberName));
			}
			else
			{
				Test.AddErrorIfFalse(TestValue == InValue, *FString::Printf(TEXT("FVariables_Shared -> Variable value did not match for %s."), InMemberName));
			}
			return true;
		}
	};
}

bool FVariables_Shared::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables_Shared -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables_Shared -> Asset has no editor data.");

	UUAFSharedVariablesEntry* Entry = EditorData->AddSharedVariablesStruct(FAnimNextParamTypeTestStruct::StaticStruct());
	UE_RETURN_ON_ERROR(Entry != nullptr, "FVariables_Shared -> Could not add shared variables struct.");

	FAnimNextModuleInstance Instance(Asset, EAnimNextModuleInitMethod::None);
	Instance.InputVariableContext = UE::UAF::FUAFInputVariableContext::Create();
	Instance.Initialize(FUAFSystemFactoryParams());

	Private::FTestReadWrite::Test<bool>(*this, Instance, TEXT("bBool"), true);
	Private::FTestReadWrite::Test<bool>(*this, Instance, TEXT("bBitfield0"), true);
	Private::FTestReadWrite::Test<bool>(*this, Instance, TEXT("bBitfield1"), true);
	Private::FTestReadWrite::Test<uint8>(*this, Instance, TEXT("Uint8"), 78);
	Private::FTestReadWrite::Test<int32>(*this, Instance, TEXT("Int32"), 4578990);
	Private::FTestReadWrite::Test<int64>(*this, Instance, TEXT("Int64"), 5235987347);
	Private::FTestReadWrite::Test<float>(*this, Instance, TEXT("Float"), 0.25f);
	Private::FTestReadWrite::Test<double>(*this, Instance, TEXT("Double"), 8756498576.0);
	Private::FTestReadWrite::Test<FName>(*this, Instance, TEXT("Name"), FName("TestName"));
	Private::FTestReadWrite::Test<FString>(*this, Instance, TEXT("String"), TEXT("TestString"));
	Private::FTestReadWrite::Test<EPropertyBagContainerType>(*this, Instance, TEXT("Enum"), EPropertyBagContainerType::Set);
	Private::FTestReadWrite::Test<FAnimNextParamType>(*this, Instance, TEXT("Struct"), FAnimNextParamType::GetType<FAnimNextParamType>());
	Private::FTestReadWrite::Test<FVector>(*this, Instance, TEXT("Vector"), FVector(1.0f, 2.0f, 3.0f));
	Private::FTestReadWrite::Test<FTransform>(*this, Instance, TEXT("Transform"), FTransform(FQuat::MakeFromRotator(FRotator(1.0f, 2.0f, 3.0f)), FVector(3.0f, 2.0f, 1.0f), FVector(1.0f, 2.0f, 3.0f)));
	Private::FTestReadWrite::Test<TObjectPtr<UObject>>(*this, Instance, TEXT("Object"), UUAFRigVMAsset::StaticClass()->GetDefaultObject());
	Private::FTestReadWrite::Test<TObjectPtr<UClass>>(*this, Instance, TEXT("Class"), UUAFRigVMAsset::StaticClass());
	Private::FTestReadWrite::Test<TSubclassOf<UObject>>(*this, Instance, TEXT("SubclassOf"), UUAFRigVMAsset::StaticClass());
	// TODO: Soft obj/class ptrs not supported yet in RigVM
//	Private::FTestReadWrite::Test<TSoftObjectPtr<UObject>>(*this, Instance, TEXT("SoftObjectPtr"), UAnimNextRigVMAsset::StaticClass()->GetDefaultObject());
//	Private::FTestReadWrite::Test<TSoftClassPtr<UObject>>(*this, Instance, TEXT("SoftClassPtr"), UAnimNextRigVMAsset::StaticClass());

	Private::FTestReadWrite::Test<TArray<bool>>(*this, Instance, TEXT("BoolArray"), { true });
	Private::FTestReadWrite::Test<TArray<uint8>>(*this, Instance, TEXT("Uint8Array"), { 78 });
	Private::FTestReadWrite::Test<TArray<int32>>(*this, Instance, TEXT("Int32Array"), { 4578990 });
	Private::FTestReadWrite::Test<TArray<int64>>(*this, Instance, TEXT("Int64Array"), { 5235987347 });
	Private::FTestReadWrite::Test<TArray<float>>(*this, Instance, TEXT("FloatArray"), { 0.25f });
	Private::FTestReadWrite::Test<TArray<double>>(*this, Instance, TEXT("DoubleArray"), { 8756498576.0 });
	Private::FTestReadWrite::Test<TArray<FName>>(*this, Instance, TEXT("NameArray"), { FName("TestName") });
	Private::FTestReadWrite::Test<TArray<FString>>(*this, Instance, TEXT("StringArray"), { TEXT("TestString") });
	Private::FTestReadWrite::Test<TArray<EPropertyBagContainerType>>(*this, Instance, TEXT("EnumArray"), { EPropertyBagContainerType::Set });
	Private::FTestReadWrite::Test<TArray<FAnimNextParamType>>(*this, Instance, TEXT("StructArray"), { FAnimNextParamType::GetType<FAnimNextParamType>() });
	Private::FTestReadWrite::Test<TArray<FVector>>(*this, Instance, TEXT("VectorArray"), { FVector(1.0f, 2.0f, 3.0f) });
	Private::FTestReadWrite::Test<TArray<FTransform>>(*this, Instance, TEXT("TransformArray"), { FTransform(FQuat::MakeFromRotator(FRotator(1.0f, 2.0f, 3.0f)), FVector(3.0f, 2.0f, 1.0f), FVector(1.0f, 2.0f, 3.0f)) });
	Private::FTestReadWrite::Test<TArray<TObjectPtr<UObject>>>(*this, Instance, TEXT("ObjectArray"), { UUAFRigVMAsset::StaticClass()->GetDefaultObject() });
	Private::FTestReadWrite::Test<TArray<TObjectPtr<UClass>>>(*this, Instance, TEXT("ClassArray"), { UUAFRigVMAsset::StaticClass() });
	Private::FTestReadWrite::Test<TArray<TSubclassOf<UObject>>>(*this, Instance, TEXT("SubclassOfArray"), { UUAFRigVMAsset::StaticClass() });
	// TODO: Soft obj/class ptrs not supported yet in RigVM
//	Private::FTestReadWrite::Test<TArray<TSoftObjectPtr<UObject>>>(*this, Instance, TEXT("SoftObjectPtrArray"), { UAnimNextRigVMAsset::StaticClass()->GetDefaultObject() });
//	Private::FTestReadWrite::Test<TArray<TSoftClassPtr<UObject>>>(*this, Instance, TEXT("SoftClassPtrArray"), { UAnimNextRigVMAsset::StaticClass() });

	bool bResult = Instance.AccessVariablesStruct<FAnimNextParamTypeTestStruct>([this](FAnimNextParamTypeTestStruct& InStruct)
	{
		auto TestValue = [this]<typename T0>(const TCHAR* InMemberName, const auto& InValue, const T0& InComparison)
		{
			// Specialize comparisons for types that dont have operator==
			if constexpr(std::is_same_v<T0, FTransform>)
			{
				AddErrorIfFalse(InComparison.Equals(InValue), *FString::Printf(TEXT("FVariables_Shared -> Set value does not match for %s."), InMemberName));
			}
			else if constexpr(std::is_same_v<T0, TArray<FTransform>>)
			{
				AddErrorIfFalse(Algo::Compare(InComparison, InValue, [](const FTransform& A, const FTransform& B){ return A.Equals(B); }), *FString::Printf(TEXT("FVariables_Shared -> Set value does not match for %s."), InMemberName));
			}
			else
			{
				AddErrorIfFalse(InValue == InComparison, *FString::Printf(TEXT("FVariables_Shared -> Set value does not match for %s."), InMemberName));
			}
		};

		TestValue(TEXT("bBool"), InStruct.bBool, true);
		TestValue(TEXT("bBitfield0"), InStruct.bBitfield0 != 0, true);
		TestValue(TEXT("bBitfield1"), InStruct.bBitfield1 != 0, true);
		TestValue(TEXT("Uint8"), InStruct.Uint8, 78);
		TestValue(TEXT("Int32"), InStruct.Int32, 4578990);
		TestValue(TEXT("Int64"), InStruct.Int64, 5235987347);
		TestValue(TEXT("Float"), InStruct.Float, 0.25f);
		TestValue(TEXT("Double"), InStruct.Double, 8756498576.0);
		TestValue(TEXT("Name"), InStruct.Name, FName("TestName"));
		TestValue(TEXT("String"), InStruct.String, FString("TestString"));
		TestValue(TEXT("Enum"), InStruct.Enum, EPropertyBagContainerType::Set);
		TestValue(TEXT("Struct"), InStruct.Struct, FAnimNextParamType::GetType<FAnimNextParamType>());
		TestValue(TEXT("Vector"), InStruct.Vector, FVector(1.0f, 2.0f, 3.0f));
		TestValue(TEXT("Transform"), InStruct.Transform, FTransform(FQuat::MakeFromRotator(FRotator(1.0f, 2.0f, 3.0f)), FVector(3.0f, 2.0f, 1.0f), FVector(1.0f, 2.0f, 3.0f)));
		TestValue(TEXT("Object"), InStruct.Object, UUAFRigVMAsset::StaticClass()->GetDefaultObject());
		TestValue(TEXT("Class"), InStruct.Class, UUAFRigVMAsset::StaticClass());
		TestValue(TEXT("SubclassOf"), InStruct.SubclassOf, UUAFRigVMAsset::StaticClass());
		// TODO: Soft obj/class ptrs not supported yet in RigVM
	//	TestValue(TEXT("SoftObjectPtr"), InStruct.SoftObjectPtr, UAnimNextRigVMAsset::StaticClass()->GetDefaultObject());
	//	TestValue(TEXT("SoftClassPtr"), InStruct.SoftClassPtr, UAnimNextRigVMAsset::StaticClass());
	});

	UE_RETURN_ON_ERROR(bResult, "FVariables_Shared -> Could not access variable struct on instance.");

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_BindingRequiresInputScope, "Animation.AnimNext.Variables.BindingRequiresInputScope", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVariables_BindingRequiresInputScope::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables_BindingRequiresInputScope -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables_BindingRequiresInputScope -> Asset has no editor data.");

	UAnimNextVariableEntry* Entry = EditorData->AddVariable(TEXT("V"), FAnimNextParamType::GetType<int32>(), TEXT("1"));
	UE_RETURN_ON_ERROR(Entry != nullptr, "FVariables_BindingRequiresInputScope -> Could not create variable.");

	// Drive the entry through its public interface (the concrete overrides are private).
	IUAFRigVMVariableInterface* Var = Cast<IUAFRigVMVariableInterface>(Entry);
	UE_RETURN_ON_ERROR(Var != nullptr, "FVariables_BindingRequiresInputScope -> Entry is not a variable interface.");

	// New variables start unbound (Internal by default).
	TestFalse(TEXT("New variable starts unbound"), Var->GetBinding().IsValid());

	// Binding is refused while the variable is not Input scope.
	AddExpectedError(TEXT("must be Input scope before it can be bound"), EAutomationExpectedErrorFlags::Contains, 0);
	Var->SetBindingType(FAnimNextUniversalObjectLocatorBindingData::StaticStruct(), false);
	TestFalse(TEXT("Binding refused on a non-Input variable"), Var->GetBinding().IsValid());

	// Once Input, binding is allowed.
	TestTrue(TEXT("Variable can be set to Input scope"), Var->SetVariableScope(EUAFVariableScope::Input, false));
	Var->SetBindingType(FAnimNextUniversalObjectLocatorBindingData::StaticStruct(), false);
	TestTrue(TEXT("Binding allowed on an Input variable"), Var->GetBinding().IsValid());

	// A bound variable is locked to Input scope; a change away from Input is refused.
	AddExpectedError(TEXT("has a binding and can only be Input scope"), EAutomationExpectedErrorFlags::Contains, 0);
	TestFalse(TEXT("Scope change refused while bound"), Var->SetVariableScope(EUAFVariableScope::Internal, false));
	TestTrue(TEXT("Scope remains Input after refused change"), Var->GetVariableScope() == EUAFVariableScope::Input);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFunctions_UndoRedoFunctionOpenInWorkspace, "Animation.AnimNext.Functions.UndoRedoFunctionOpenInWorkspace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Opening a function's document after undo/redo of its creation must focus the function's
// own graph, not the asset's root graph document.
bool FFunctions_UndoRedoFunctionOpenInWorkspace::RunTest(const FString& InParameters)
{
	const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);

	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	// The workspace editor resolves assets through the asset registry, so the asset needs an
	// in-memory content package, not the transient package
	UPackage* Package = CreatePackage(TEXT("/Game/UAFTests/AG_UndoRedoOpen"));
	UE_RETURN_ON_ERROR(Package != nullptr, "FFunctions_UndoRedoFunctionOpenInWorkspace -> Could not create package");
	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFAnimGraphFactory::StaticClass());
	UUAFAnimGraph* Asset = CastChecked<UUAFAnimGraph>(Factory->FactoryCreateNew(UUAFAnimGraph::StaticClass(), Package, TEXT("AG_UndoRedoOpen"), RF_Public | RF_Standalone | RF_Transactional, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FFunctions_UndoRedoFunctionOpenInWorkspace -> Could not create asset");
	FAssetRegistryModule::AssetCreated(Asset);
	ON_SCOPE_EXIT
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllAssetEditors();
		if (UObject* ToDiscard = StaticFindObject(UUAFAnimGraph::StaticClass(), nullptr, TEXT("/Game/UAFTests/AG_UndoRedoOpen.AG_UndoRedoOpen")))
		{
			ToDiscard->ClearFlags(RF_Public | RF_Standalone);
			ToDiscard->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_AllowPackageLinkerMismatch);
			ToDiscard->MarkAsGarbage();
		}
	};

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FFunctions_UndoRedoFunctionOpenInWorkspace -> Asset has no editor data");
	EditorData->SetFlags(RF_Transactional);

	UE::Workspace::IWorkspaceEditorModule& WorkspaceModule = FModuleManager::LoadModuleChecked<UE::Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
	UE::Workspace::IWorkspaceEditor* WorkspaceEditorPtr = WorkspaceModule.OpenWorkspaceForObject(Asset, UE::Workspace::EOpenWorkspaceMethod::Default, UAnimNextWorkspaceFactory::StaticClass());
	UE_RETURN_ON_ERROR(WorkspaceEditorPtr != nullptr, "FFunctions_UndoRedoFunctionOpenInWorkspace -> Could not open workspace editor");
	TSharedRef<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = StaticCastSharedRef<UE::Workspace::IWorkspaceEditor>(WorkspaceEditorPtr->AsShared());

	URigVMLibraryNode* Function = nullptr;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Adding new Function")));
		Function = EditorData->AddFunction(TEXT("NewFunction"), true);
	}
	UE_RETURN_ON_ERROR(Function != nullptr, "FFunctions_UndoRedoFunctionOpenInWorkspace -> Could not create function");

	// Mirrors the outliner double-click: navigate the current document to the function
	auto OpenFunctionAndGetFocusedObject = [&WorkspaceEditor](const URigVMLibraryNode* InFunction) -> const UObject*
	{
		UE::UAF::Editor::FUtils::OpenFunctionInWorkspace(WorkspaceEditor, InFunction);
		return WorkspaceEditor->GetFocusedWorkspaceDocument().Object;
	};

	const UObject* FirstFocus = OpenFunctionAndGetFocusedObject(Function);
	TestTrue(TEXT("First open focuses the function's graph"),
		FirstFocus != nullptr && FirstFocus == EditorData->GetEditorObjectForRigVMGraph(Function->GetContainedGraph()));

	UE_RETURN_ON_ERROR(GEditor->UndoTransaction(), "FFunctions_UndoRedoFunctionOpenInWorkspace -> Undo failed");
	UE_RETURN_ON_ERROR(GEditor->RedoTransaction(), "FFunctions_UndoRedoFunctionOpenInWorkspace -> Redo failed");

	URigVMLibraryNode* RestoredFunction = EditorData->GetRigVMClient()->GetFunctionLibrary()->FindFunction(TEXT("NewFunction"));
	UE_RETURN_ON_ERROR(RestoredFunction != nullptr, "FFunctions_UndoRedoFunctionOpenInWorkspace -> Function not restored by redo");

	// Navigate back to the asset's root document first, as a user double-clicking the root
	// asset in the outliner would
	WorkspaceEditor->OpenObjects({ Asset });

	const UObject* SecondFocus = OpenFunctionAndGetFocusedObject(RestoredFunction);
	UObject* ExpectedGraph = EditorData->GetEditorObjectForRigVMGraph(RestoredFunction->GetContainedGraph());
	TestNotNull(TEXT("Function graph resolves to an editor graph after undo/redo"), ExpectedGraph);
	TestTrue(TEXT("Reopening the function after undo/redo focuses its own graph"),
		SecondFocus != nullptr && SecondFocus == ExpectedGraph);
	// The focused document must be bound to the restored model graph - a stale binding to the
	// pre-undo model presents as an empty, uneditable graph and crashes on node creation
	if (const URigVMEdGraph* FocusedEdGraph = Cast<URigVMEdGraph>(SecondFocus))
	{
		TestTrue(TEXT("Focused function document is bound to the restored model graph"),
			FocusedEdGraph->GetModel() == RestoredFunction->GetContainedGraph());
	}

	// The outliner's double-click routes through the item's cached node pointer. After the
	// undo/redo replay recreates the node, that pointer is the stale pre-undo object - opening
	// through it must still land on the restored function's live graph
	const UObject* StaleFocus = OpenFunctionAndGetFocusedObject(Function);
	const URigVMEdGraph* StaleFocusedEdGraph = Cast<URigVMEdGraph>(StaleFocus);
	TestTrue(TEXT("Opening via the pre-undo function pointer focuses the restored function's graph"),
		StaleFocusedEdGraph != nullptr && StaleFocusedEdGraph->GetModel() == RestoredFunction->GetContainedGraph());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSystem_WorldNotRetainedAfterTeardown, "Animation.UAF.System.WorldNotRetainedAfterTeardown", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A world that hosted a UAF system must be garbage-collectable once the system is released.
// A retained world trips the editor's world-leak fatal check when another level is opened.
bool FSystem_WorldNotRetainedAfterTeardown::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* System = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("Sys_WorldLeak"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(System != nullptr, "FSystem_WorldNotRetainedAfterTeardown -> Failed to create system");

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("UAFWorldLeakTest"));
	UE_RETURN_ON_ERROR(World != nullptr, "FSystem_WorldNotRetainedAfterTeardown -> Failed to create world");
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	{
		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::InitializeAndRun, UE::UAF::FUAFInputVariableContext::Create());
		UE_RETURN_ON_ERROR(SystemRef.IsValid(), "FSystem_WorldNotRetainedAfterTeardown -> System reference invalid");
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.016f);
		SystemRef.Reset();
	}

	// The component route registers tick functions and event dependencies - exercise it too
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UE_RETURN_ON_ERROR(Actor != nullptr, "FSystem_WorldNotRetainedAfterTeardown -> Failed to spawn actor");
		UUAFComponent* Component = NewObject<UUAFComponent>(Actor);
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(System));
		Component->RegisterComponent();
		static_cast<UActorComponent*>(Component)->Activate();
		World->Tick(LEVELTICK_All, 0.016f);
		World->Tick(LEVELTICK_All, 0.016f);
	}

	TWeakObjectPtr<UWorld> WeakWorld = World;
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	World = nullptr;

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	if (WeakWorld.IsValid())
	{
		FReferenceChainSearch RefChainSearch(WeakWorld.Get(), EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::PrintResults);
		AddError(FString::Printf(TEXT("World is still referenced after system teardown:\n%s"), *RefChainSearch.GetRootPath()));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_FindReplaceCrossAssetPlainNode, "Animation.AnimNext.Variables.FindReplaceCrossAssetPlainNode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Older content references another asset's variable through a plain (name-only) variable
// node. Find-and-replace must treat that node as a use of the searched variable and replace
// it with a qualified reference.
bool FVariables_FindReplaceCrossAssetPlainNode::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	auto MakeSharedVariablesAsset = [](const TCHAR* InName) -> UUAFSharedVariables*
	{
		UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSharedVariablesFactory::StaticClass());
		UUAFSharedVariables* Asset = CastChecked<UUAFSharedVariables>(Factory->FactoryCreateNew(UUAFSharedVariables::StaticClass(), GetTransientPackage(), InName, RF_Transient, nullptr, nullptr, NAME_None));
		if (UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset))
		{
			EditorData->AddVariable(TEXT("TrajX"), FAnimNextParamType::GetType<float>(), TEXT("0.0"));
		}
		return Asset;
	};

	UUAFSharedVariables* ProviderA = MakeSharedVariablesAsset(TEXT("SV_ProviderA"));
	UUAFSharedVariables* ProviderB = MakeSharedVariablesAsset(TEXT("SV_ProviderB"));
	UE_RETURN_ON_ERROR(ProviderA != nullptr && ProviderB != nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> Failed to create providers");

	UFactory* SystemFactory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* System = CastChecked<UUAFSystem>(SystemFactory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("Sys_FindReplace"), RF_Transient, nullptr, nullptr, NAME_None));
	UUAFRigVMAssetEditorData* SystemEditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(System);
	UE_RETURN_ON_ERROR(SystemEditorData != nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> System has no editor data");

	// Reference the search provider so its variable is a resolvable external of this asset
	UE_RETURN_ON_ERROR(SystemEditorData->AddSharedVariables(ProviderA) != nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> Could not reference provider A");

	// A legacy-style plain variable node: bare name, no provider qualifier, name not declared
	// on the system itself
	URigVMEdGraph* EventEdGraph = nullptr;
	for (UUAFRigVMAssetEntry* Entry : SystemEditorData->Entries)
	{
		if (IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
		{
			EventEdGraph = GraphInterface->GetEdGraph();
			break;
		}
	}
	UE_RETURN_ON_ERROR(EventEdGraph != nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> No event graph");

	URigVMController* Controller = EventEdGraph->GetController();
	UE_RETURN_ON_ERROR(Controller != nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> No controller");
	URigVMVariableNode* PlainNode = Controller->AddVariableNode(TEXT("TrajX"), TEXT("float"), nullptr, /*bIsGetter=*/ true, TEXT(""), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ false);
	UE_RETURN_ON_ERROR(PlainNode != nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> Could not create plain variable node");
	UE_RETURN_ON_ERROR(Cast<UUAFSharedVariableNode>(PlainNode) == nullptr, "FVariables_FindReplaceCrossAssetPlainNode -> Node is unexpectedly qualified");

	const FAnimNextSoftVariableReference Search = FAnimNextSoftVariableReference::FromName(TEXT("TrajX"), FSoftObjectPath(ProviderA));
	const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("TrajX"), FSoftObjectPath(ProviderB));
	// Both providers stay referenced after the replace, so the same-name overlap is reported
	AddExpectedError(TEXT("overlapping Name"), EAutomationExpectedErrorFlags::Contains, 0);
	UncookedOnly::FUtils::ReplaceVariableReferences(SystemEditorData, Search, Replace, /*bForceReplace=*/ false, /*bSetupUndoRedo=*/ false, /*bPrintPythonCommands=*/ false);

	// The plain node is now a fully-qualified reference to the replacement provider
	const UUAFSharedVariableNode* SharedNode = nullptr;
	for (URigVMNode* Node : EventEdGraph->GetModel()->GetNodes())
	{
		if (const UUAFSharedVariableNode* Candidate = Cast<UUAFSharedVariableNode>(Node))
		{
			SharedNode = Candidate;
			break;
		}
	}
	TestNotNull(TEXT("Plain node was replaced with a shared variable node"), SharedNode);
	if (SharedNode != nullptr)
	{
		TestEqual(TEXT("Replaced node keeps the variable name"), SharedNode->GetVariableName(), FName(TEXT("TrajX")));
		const URigVMNode* BaseNode = SharedNode;
		TestTrue(TEXT("Replaced node references the replacement provider"), BaseNode->GetNodeSubTitle().Contains(TEXT("SV_ProviderB")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFunctions_UndoRedoFunctionCreation, "Animation.AnimNext.Functions.UndoRedoFunctionCreation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Undo/redo of a function's creation must leave its contained graph with a working editor
// graph. A broken mapping opens an empty top-level graph tab on double-click and crashes on
// node creation.
bool FFunctions_UndoRedoFunctionCreation::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FFunctions_UndoRedoFunctionCreation -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FFunctions_UndoRedoFunctionCreation -> Asset has no editor data.");
	Asset->SetFlags(RF_Transactional);
	EditorData->SetFlags(RF_Transactional);

	URigVMLibraryNode* Function = nullptr;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Adding new Function")));
		Function = EditorData->AddFunction(TEXT("NewFunction"), true);
	}
	UE_RETURN_ON_ERROR(Function != nullptr, "FFunctions_UndoRedoFunctionCreation -> Could not create function.");
	TestNotNull(TEXT("Function graph has an editor graph after creation"), EditorData->GetEditorObjectForRigVMGraph(Function->GetContainedGraph()));

	UE_RETURN_ON_ERROR(GEditor->UndoTransaction(), "FFunctions_UndoRedoFunctionCreation -> Undo failed.");
	TestNull(TEXT("Function is gone after undo"), EditorData->GetRigVMClient()->GetFunctionLibrary()->FindFunction(TEXT("NewFunction")));

	UE_RETURN_ON_ERROR(GEditor->RedoTransaction(), "FFunctions_UndoRedoFunctionCreation -> Redo failed.");

	URigVMLibraryNode* RestoredFunction = EditorData->GetRigVMClient()->GetFunctionLibrary()->FindFunction(TEXT("NewFunction"));
	UE_RETURN_ON_ERROR(RestoredFunction != nullptr, "FFunctions_UndoRedoFunctionCreation -> Function not restored by redo.");

	UObject* EditorObject = EditorData->GetEditorObjectForRigVMGraph(RestoredFunction->GetContainedGraph());
	TestNotNull(TEXT("Function graph has an editor graph after undo/redo"), EditorObject);
	if (URigVMEdGraph* EdGraph = Cast<URigVMEdGraph>(EditorObject))
	{
		TestTrue(TEXT("Restored editor graph is a function definition"), EdGraph->bIsFunctionDefinition);
		TestFalse(TEXT("Restored editor graph is not trashed"), EdGraph->GetName().StartsWith(TEXT("TRASH_")));
		// The editor graph must be bound to the restored model graph - a stale binding to the
		// pre-undo model presents as an empty, uneditable graph and crashes on node creation
		TestTrue(TEXT("Restored editor graph is bound to the restored model graph"),
			EdGraph->GetModel() == RestoredFunction->GetContainedGraph());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_NativeStructUnsupportedMember, "Animation.AnimNext.Variables.NativeStructUnsupportedMember", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Native shared-variable structs can contain members with no RigVM representation (e.g. the
// FText in FActorRecordedProperty). Adding such a struct must not assert during compile.
// The compiled bag and the external-variable gather both skip the member with a reported
// error, so the layouts stay consistent.
bool FVariables_NativeStructUnsupportedMember::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables_NativeStructUnsupportedMember -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables_NativeStructUnsupportedMember -> Asset has no editor data.");

	AddExpectedError(TEXT("has unsupported variable type"), EAutomationExpectedErrorFlags::Contains, 0);
	AddExpectedError(TEXT("is not valid"), EAutomationExpectedErrorFlags::Contains, 0);
	UUAFSharedVariablesEntry* Entry = EditorData->AddSharedVariablesStruct(FAnimNextUnsupportedMemberTestStruct::StaticStruct());
	UE_RETURN_ON_ERROR(Entry != nullptr, "FVariables_NativeStructUnsupportedMember -> Could not add struct entry.");

	// The supported member survives in the external variable layout; the unsupported one is skipped
	TArray<FRigVMExternalVariable> ExternalVariables;
	UncookedOnly::FUtils::GetExternalVariables(EditorData, ExternalVariables);
	TestTrue(TEXT("Supported struct member is gathered"), ExternalVariables.ContainsByPredicate([](const FRigVMExternalVariable& InVariable)
	{
		return InVariable.GetName() == TEXT("bEnabled");
	}));
	TestFalse(TEXT("Unsupported struct member is skipped"), ExternalVariables.ContainsByPredicate([](const FRigVMExternalVariable& InVariable)
	{
		return InVariable.GetName() == TEXT("Label");
	}));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariables_BoundNonInputCompile, "Animation.AnimNext.Variables.BoundNonInputCompile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Older content can serialize a binding on a non-Input variable; load-time migration cannot
// always resolve it. The compile must report the scope error but keep the variable. Dropping
// it desyncs the property bag from the external-variable gathers and trips the layout
// validation ensure.
bool FVariables_BoundNonInputCompile::RunTest(const FString& InParameters)
{
	ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
	UUAFSystem* Asset = CastChecked<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(), TEXT("TestAsset"), RF_Transient, nullptr, nullptr, NAME_None));
	UE_RETURN_ON_ERROR(Asset != nullptr, "FVariables_BoundNonInputCompile -> Failed to create asset");

	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	UE_RETURN_ON_ERROR(EditorData != nullptr, "FVariables_BoundNonInputCompile -> Asset has no editor data.");

	UAnimNextVariableEntry* Entry = EditorData->AddVariable(TEXT("V"), FAnimNextParamType::GetType<int32>(), TEXT("1"));
	UE_RETURN_ON_ERROR(Entry != nullptr, "FVariables_BoundNonInputCompile -> Could not create variable.");

	UniversalObjectLocator::FParseStringParams ParseStringParams;
	ParseStringParams.Flags |= UniversalObjectLocator::EParseStringFlags::ErrorMessaging;

	// Recreate the legacy serialized state by writing the members directly (this test is a friend)
	TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData> Binding = TInstancedStruct<FAnimNextUniversalObjectLocatorBindingData>::Make();
	FAnimNextUniversalObjectLocatorBindingData& BindingData = Binding.GetMutable<FAnimNextUniversalObjectLocatorBindingData>();
	BindingData.Type = FAnimNextUniversalObjectLocatorBindingType::Property;
	BindingData.Property = UAnimNextTestFuncLib::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UAnimNextTestFuncLib, ValueA));
	UE_RETURN_ON_ERROR(BindingData.Property != nullptr, TEXT("Could not find property."));
	UE::UniversalObjectLocator::FParseStringResult ParseResult = BindingData.Locator.TryParseString(TEXT("uobj://animobjfunc?&payload0=/Script/UAFTestSuite.AnimNextTestFuncLib:GetObj"), ParseStringParams);
	UE_RETURN_ON_ERROR(ParseResult.bSuccess, TEXT("Could not parse locator."));
	Entry->Binding.BindingData = MoveTemp(Binding);
	Entry->Scope = EUAFVariableScope::Internal;

	// The compile reports the inert binding but must succeed. A hard error skips all bytecode
	// generation and ships a no-op VM in cooked builds.
	AddExpectedError(TEXT("has a binding but is not Input scope"), EAutomationExpectedErrorFlags::Contains, 0);
	EditorData->RecompileVM();
	TestFalse(TEXT("Compile succeeded despite the inert legacy binding"), EditorData->bErrorsDuringCompilation);

	TArray<FRigVMExternalVariable> ExternalVariables;
	UncookedOnly::FUtils::GetExternalVariables(EditorData, ExternalVariables);
	TestTrue(TEXT("Bound non-Input variable remains in the variable layout"), ExternalVariables.ContainsByPredicate([](const FRigVMExternalVariable& InVariable)
	{
		return InVariable.GetName() == TEXT("V");
	}));

	return true;
}

}

#endif	// WITH_DEV_AUTOMATION_TESTS

FAnimNextTests_TestOperation_Execute()
{
	Result = A + B;
}

FAnimNextTests_PrintResult_Execute()
{
	ExecuteContext.Logf(EMessageSeverity::Info, TEXT("Result = %d"), Result);
}
