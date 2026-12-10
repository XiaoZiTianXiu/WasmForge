// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "BindableValueFunctionTests.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "FunctionReferenceTestTypes.h"
#include "CQTest.h"

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "BindingPropertyUtils.h"
#include "Editor.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/StrongObjectPtr.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFCallFunctionNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMCore/RigVMStruct.h"
#include "RigVMFunctions/Math/RigVMFunction_MathInt.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMFunctionEntryNode.h"
#include "RigVMModel/Nodes/RigVMFunctionReturnNode.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableValueCustomization.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "RigVMTypeUtils.h"
#include "Script/UAFRigVMComponent.h"
#include "Script/UAFScriptComponent.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/GarbageCollection.h"
#include "UObject/GCObject.h"
#include "UAFAssetInstance.h"
#include "UAFBindableArrayTestTypes.h"
#include "UAFBindableBitfieldTestTypes.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UncookedOnlyUtils.h"
#include "NativeInputVariableTestTypes.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "AnimNextExecuteContext.h"
#include "Component/AnimNextComponent.h"
#include "Factory/UAFSystemFactoryParams.h"
#include "Module/AnimNextModuleContextData.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "Variables/UAFInputVariableContext.h"

// Enables the characterization test that pins the pre-fix bitfield-bool sub-property behavior.
// It must pass against the unfixed resolver and fail against the fixed one; off by default.
#ifndef UAF_TEST_BITFIELD_BOOL_PREFIX_BEHAVIOR
#define UAF_TEST_BITFIELD_BOOL_PREFIX_BEHAVIOR 0
#endif

// ---------------------------------------------------------------------------
// Test fixture — friend of FUAFAssetInstance for accessing protected members
// ---------------------------------------------------------------------------

namespace UE::UAF::Tests
{

struct FUAFBindingTestFixture
{
	static void InitInstanceFromAsset(FUAFAssetInstance& InInstance, const UUAFRigVMAsset* InAsset)
	{
		InInstance.Asset = InAsset;
		InInstance.InitializeVariables();
		InInstance.CopyDefaultComponents();
		InInstance.BindDefaultComponents();
		// Ensure the RigVM component exists — it may not be in the asset's default
		// components, so GetComponent lazily creates it and calls OnBindToInstance
		// which sets up the VM, execution context, and external variable runtime data.
		[[maybe_unused]] FUAFRigVMComponent& RigVMComponent = InInstance.GetOrAddComponent<FUAFRigVMComponent>();
	}

	// Initializes a System instance as a root that hosted instances can call back into
	static void InitModuleInstance(FAnimNextModuleInstance& InInstance)
	{
		InInstance.InputVariableContext = UE::UAF::FUAFInputVariableContext::Create();
		InInstance.Initialize(FUAFSystemFactoryParams());
		[[maybe_unused]] FUAFRigVMComponent& RigVMComponent = InInstance.GetOrAddComponent<FUAFRigVMComponent>();
	}
};

} // namespace UE::UAF::Tests

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace
{

using FFixture = UE::UAF::Tests::FUAFBindingTestFixture;

/** Creates an empty UUAFSystem asset for hosting test variables / functions. */
UUAFSystem* CreateEmptySystemAsset()
{
	return CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
}

UUAFSystem* CreateAssetWithParameterlessFunction(
	const FString& InFunctionName,
	const FString& InReturnCPPType,
	const FString& InDefaultValue,
	const FName& InReturnCPPTypeObjectPath = NAME_None)
{
	UUAFSystem* Asset = CreateEmptySystemAsset();

	URigVMLibraryNode* FuncNode = UAFTestsUtilities::AddFunctionNode(Asset, InFunctionName);
	UAFTestsUtilities::AddPin(Asset, FuncNode, ERigVMPinDirection::Output,
		TEXT("ReturnValue"), InReturnCPPType, InReturnCPPTypeObjectPath, InDefaultValue);

	// Mark the function as public so BuildFunctionHeadersContext includes it and
	// BuildFunctionWrapperEvents creates the proper wrapper entry + external variables.
	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, FName(InFunctionName));

	// Recompile — now the function is public, BuildFunctionWrapperEvents will create
	// wrapper events with external variables, populating FunctionData on the asset.
	UUAFRigVMAssetLibrary::RecompileVM(Asset);

	return Asset;
}

/** Creates a System with a public function GetFrameDelta that returns the Delta Time of the context it runs in. */
UUAFSystem* CreateAssetWithDeltaTimeFunction()
{
	UUAFSystem* Asset = CreateEmptySystemAsset();
	if (!UAFTestsUtilities::AddDeltaTimeFunction(Asset))
	{
		return nullptr;
	}

	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/** Reads the Delta Time held by an instance's own RigVM context. */
float GetContextDeltaTime(FUAFAssetInstance& InInstance)
{
	FRigVMExtendedExecuteContext& Context = InInstance.GetOrAddComponent<FUAFRigVMComponent>().GetExtendedExecuteContext();
	return Context.GetPublicDataSafe<FAnimNextExecuteContext>().GetDeltaTime<float>();
}

/** A function binding to InReference, passing InArguments. */
FUAFPropertyBinding MakeFunctionBinding(const FAnimNextFunctionReference& InReference, TArray<FUAFFunctionArgument> InArguments = {})
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Function;
	Binding.FunctionCall = FUAFFunctionCall(InReference, MoveTemp(InArguments));
	return Binding;
}

/** A function binding to the function called InFunctionName on InAsset, found by its event name only (no GUID), passing InArguments. */
FUAFPropertyBinding MakeFunctionBinding(FName InFunctionName, const UUAFRigVMAsset* InAsset, TArray<FUAFFunctionArgument> InArguments = {})
{
	return MakeFunctionBinding(FAnimNextFunctionReference::FromEventName(UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(InFunctionName), InAsset), MoveTemp(InArguments));
}

/** An argument holding InBindable for the function input called InName. */
template<typename BindableType>
FUAFFunctionArgument MakeArgument(FName InName, const BindableType& InBindable)
{
	// Names the concrete type, because Make(InBindable) can pick its variadic overload and construct the base type.
	return FUAFFunctionArgument(InName, TInstancedStruct<FBindableValueBase>::Make<BindableType>(InBindable));
}

/** Builds a function reference that is not None, for tests that never call it. */
FAnimNextFunctionReference MakeUncalledFunctionReference()
{
	FRigVMGraphFunctionHeader Header;
	Header.Name = TEXT("UncalledFunction");
	Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid::NewGuid());
	return FAnimNextFunctionReference::FromHeader(Header, nullptr);
}

/** Creates an asset holding a public function MeetsLOD(LODThreshold) that returns whether the int32 LODThreshold is greater than 4. */
UUAFSystem* CreateAssetWithMeetsLODFunction()
{
	UUAFSystem* Asset = CreateEmptySystemAsset();

	URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("MeetsLOD"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input,
		TEXT("LODThreshold"), TEXT("int32"), NAME_None, TEXT("3"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Output,
		TEXT("ReturnValue"), TEXT("bool"), NAME_None, TEXT("true"));

	URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
	URigVMUnitNode* Compare = Controller->AddUnitNode(FRigVMFunction_MathIntGreater::StaticStruct());
	Controller->AddLink(FunctionNode->GetEntryNode()->FindPin(TEXT("LODThreshold")), Compare->FindPin(TEXT("A")));
	Controller->SetPinDefaultValue(Compare->FindPin(TEXT("B"))->GetPinPath(), TEXT("4"));
	Controller->AddLink(Compare->FindPin(TEXT("Result")), FunctionNode->GetReturnNode()->FindPin(TEXT("ReturnValue")));

	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, TEXT("MeetsLOD"));
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/** Creates an asset holding a public function Identity(Input) that returns Input, which is of InCPPType and, for a struct, enum or object type, of InTypeObject. */
UUAFSystem* CreateAssetWithIdentityFunction(const FString& InCPPType, const FString& InDefaultValue, const UObject* InTypeObject = nullptr)
{
	UUAFSystem* Asset = CreateEmptySystemAsset();

	const FName TypePath = InTypeObject != nullptr ? FName(InTypeObject->GetPathName()) : NAME_None;
	URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("Identity"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input,
		TEXT("Input"), InCPPType, TypePath, InDefaultValue);
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Output,
		TEXT("ReturnValue"), InCPPType, TypePath, InDefaultValue);

	URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
	Controller->AddLink(FunctionNode->GetEntryNode()->FindPin(TEXT("Input")), FunctionNode->GetReturnNode()->FindPin(TEXT("ReturnValue")));

	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, TEXT("Identity"));
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/**
 * Creates an asset holding a public function GetInput(First, Second) that returns Second.
 * Both inputs are int32.
 * ReturnValue is declared between the inputs, so code that assumes the only output is the first or last argument fails.
 */
UUAFSystem* CreateAssetWithTwoInputFunction()
{
	UUAFSystem* Asset = CreateEmptySystemAsset();

	URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("GetInput"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input,
		TEXT("First"), TEXT("int32"), NAME_None, TEXT("3"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Output,
		TEXT("ReturnValue"), TEXT("int32"), NAME_None, TEXT("0"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input,
		TEXT("Second"), TEXT("int32"), NAME_None, TEXT("5"));

	URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
	Controller->AddLink(FunctionNode->GetEntryNode()->FindPin(TEXT("Second")), FunctionNode->GetReturnNode()->FindPin(TEXT("ReturnValue")));

	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, TEXT("GetInput"));
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/**
 * Creates an asset holding a public function StoreInput(Input) that writes the int32 Input into the int32 variable Stored, which starts at -1.
 * StoreInput has no outputs, so running it is only visible through Stored.
 * Returns null when the function's graph can't be built.
 */
UUAFSystem* CreateAssetWithStoreInputFunction()
{
	UUAFSystem* Asset = CreateEmptySystemAsset();
	UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<int32>(), TEXT("Stored"), TEXT("-1"));

	URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("StoreInput"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input,
		TEXT("Input"), TEXT("int32"), NAME_None, TEXT("3"));

	URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
	URigVMVariableNode* SetStored = Controller->AddVariableNode(TEXT("Stored"), TEXT("int32"), nullptr, /*bIsGetter=*/ false, FString(), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ false);
	const FString ExecuteContextName = FRigVMStruct::ExecuteContextName.ToString();
	URigVMPin* EntryExecute = FunctionNode->GetEntryNode()->FindPin(ExecuteContextName);
	URigVMPin* ReturnExecute = FunctionNode->GetReturnNode()->FindPin(ExecuteContextName);
	if (SetStored == nullptr || EntryExecute == nullptr || ReturnExecute == nullptr)
	{
		return nullptr;
	}

	Controller->AddLink(EntryExecute, SetStored->FindPin(ExecuteContextName));
	Controller->AddLink(SetStored->FindPin(ExecuteContextName), ReturnExecute);
	Controller->AddLink(FunctionNode->GetEntryNode()->FindPin(TEXT("Input")), SetStored->FindPin(TEXT("Value")));

	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, TEXT("StoreInput"));
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/** Creates an asset holding a public function GetPair() with the two int32 outputs First and Second. */
UUAFSystem* CreateAssetWithTwoOutputFunction()
{
	UUAFSystem* Asset = CreateEmptySystemAsset();

	URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("GetPair"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Output,
		TEXT("First"), TEXT("int32"), NAME_None, TEXT("1"));
	UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Output,
		TEXT("Second"), TEXT("int32"), NAME_None, TEXT("2"));

	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, TEXT("GetPair"));
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/** Creates a binding using GUID + EventName (rename-robust). */
FUAFPropertyBinding MakeFunctionBindingWithGuid(FName InFunctionName, const UUAFRigVMAsset* InAsset)
{
	FGuid FunctionGuid = UUAFTestBlueprintLibrary::GetFunctionGuid(InAsset, InFunctionName);

	// Build the reference with GUID via a temporary header
	FRigVMGraphFunctionHeader TempHeader;
	TempHeader.Name = InFunctionName;
	TempHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FunctionGuid);
	return MakeFunctionBinding(FAnimNextFunctionReference::FromHeader(TempHeader, InAsset));
}

/** Builds a minimal FRigVMGraphFunctionHeader with a single output argument of the given type. */
FRigVMGraphFunctionHeader MakeTestFunctionHeader(FName InCPPType, UObject* InCPPTypeObject = nullptr)
{
	FRigVMGraphFunctionHeader Header;
	Header.Name = TEXT("TestFunc");

	// Add execute context argument (always present, should be ignored by filters)
	FRigVMGraphFunctionArgument ExecArg;
	ExecArg.Name = TEXT("ExecuteContext");
	ExecArg.CPPType = TEXT("FAnimNextExecuteContext");
	ExecArg.Direction = ERigVMPinDirection::IO;
	Header.Arguments.Add(ExecArg);

	// Add output argument (return value)
	FRigVMGraphFunctionArgument OutputArg;
	OutputArg.Name = TEXT("ReturnValue");
	OutputArg.CPPType = InCPPType;
	OutputArg.CPPTypeObject = InCPPTypeObject;
	OutputArg.Direction = ERigVMPinDirection::Output;
	Header.Arguments.Add(OutputArg);

	return Header;
}

/** Resolves the real header for a function on the asset via the editor-data name lookup. */
FRigVMGraphFunctionHeader ResolveHeaderByName(FName InFunctionName, const UUAFRigVMAsset* InAsset)
{
	const FAnimNextFunctionReference NameReference = FAnimNextFunctionReference::FromEventName(
		UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(InFunctionName), InAsset);
	return UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(NameReference);
}

/** Reports the objects held by Value to the garbage collector through native reference collection only. */
struct FBindableReferenceOwner : FGCObject
{
	FInstancedStruct Value;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override
	{
		Value.AddStructReferencedObjects(Collector);
	}

	virtual FString GetReferencerName() const override
	{
		return TEXT("FBindableReferenceOwner");
	}
};

/** Builds a reference stamped with the legacy variant Guid, as FromHeader did before UE-387884 was fixed. */
FAnimNextFunctionReference MakeStaleVariantGuidReference(const FRigVMGraphFunctionHeader& InHeader, const UUAFRigVMAsset* InAsset)
{
	FRigVMGraphFunctionHeader StaleHeader = InHeader;
	StaleHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), InHeader.Variant.Guid);
	return FAnimNextFunctionReference::FromHeader(StaleHeader, InAsset);
}

/** Tests return type compatibility using the same check as the function picker filter. */
bool IsReturnTypeCompatible(const FAnimNextParamType& InTargetType, FName InReturnCPPType, UObject* InCPPTypeObject = nullptr)
{
	FRigVMTemplateArgumentType RigVMArgType(InReturnCPPType, InCPPTypeObject);
	FAnimNextParamType ReturnType = FAnimNextParamType::FromRigVMTemplateArgument(RigVMArgType);
	return UE::UAF::FParamUtils::GetCompatibility(InTargetType, ReturnType).IsCompatibleWithDataLoss();
}

const FName BitfieldBoolVariableName(TEXT("BitfieldBools"));

/** Creates an asset hosting one FUAFBitfieldBoolTestStruct variable. */
UUAFSystem* CreateAssetWithBitfieldBoolVariable()
{
	UUAFSystem* Asset = CreateEmptySystemAsset();
	UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<FUAFBitfieldBoolTestStruct>(), BitfieldBoolVariableName.ToString());
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

/** Every bit set to !bValue except InMember, so a neighboring bit leaking into the read is visible. */
FUAFBitfieldBoolTestStruct MakeBitfieldBools(FName InMember, bool bValue)
{
	FUAFBitfieldBoolTestStruct Bits;
	Bits.bLow = Bits.bMid = Bits.bHigh = !bValue;
	Bits.bWide0 = Bits.bWide1 = Bits.bWide2 = Bits.bWide3 = Bits.bWide4 = !bValue;
	Bits.bWide5 = Bits.bWide6 = Bits.bWide7 = Bits.bWide8 = Bits.bWide9 = !bValue;
	if (InMember == TEXT("bLow")) { Bits.bLow = bValue; }
	else if (InMember == TEXT("bMid")) { Bits.bMid = bValue; }
	else if (InMember == TEXT("bHigh")) { Bits.bHigh = bValue; }
	else if (InMember == TEXT("bWide9")) { Bits.bWide9 = bValue; }
	return Bits;
}

/**
 * Stores InBits in the variable and resolves an FBindableBool sub-property binding to InMember.
 * Returns the raw byte of the resolved bool: a correct read is exactly 0 or 1. The constant is set
 * to the opposite of the expected value so a silently ignored binding cannot pass either.
 */
uint8 ResolveBitfieldBoolRaw(FUAFAssetInstance& InInstance, const UUAFRigVMAsset* InAsset, FName InMember, const FUAFBitfieldBoolTestStruct& InBits, bool bExpected)
{
	const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(BitfieldBoolVariableName, InAsset);
	if (InInstance.SetVariable(Reference, InBits) != EPropertyBagResult::Success)
	{
		return 0xFF;
	}

	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::SubProperty;
	Binding.SourceVariable = Reference;
	Binding.SubPropertyPath.FromString(InMember.ToString());

	FBindableBool Field;
	Field.SetConstantValue(!bExpected);
	Field.SetBinding(MoveTemp(Binding));

	const bool bResolved = Field.GetValue(&InInstance);
	uint8 Raw = 0;
	FMemory::Memcpy(&Raw, &bResolved, sizeof(Raw));
	return Raw;
}

/** Creates an asset hosting one variable of InType, recompiled so instances pick it up. */
UUAFSystem* CreateAssetWithVariable(const FAnimNextParamType& InType, FName InName)
{
	UUAFSystem* Asset = CreateEmptySystemAsset();
	UAFTestsUtilities::AddVariable(Asset, InType, InName.ToString());
	UUAFRigVMAssetLibrary::RecompileVM(Asset);
	return Asset;
}

FUAFPropertyBinding MakeVariableSourceBinding(EUAFBindingSourceType InSourceType, FName InVariableName, const UUAFRigVMAsset* InAsset, const TCHAR* InSubPropertyPath = nullptr)
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = InSourceType;
	Binding.SourceVariable = FAnimNextVariableReference::FromName(InVariableName, InAsset);
	if (InSubPropertyPath != nullptr)
	{
		Binding.SubPropertyPath.FromString(InSubPropertyPath);
	}
	return Binding;
}

/** Finds the handle of UUAFBindableFunctionTestObject::Value among a property row generator's rows. */
TSharedPtr<IPropertyHandle> FindTestValueHandle(const TArray<TSharedRef<IDetailTreeNode>>& InNodes)
{
	for (const TSharedRef<IDetailTreeNode>& Node : InNodes)
	{
		const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
		if (Handle.IsValid() && Handle->GetProperty() != nullptr
			&& Handle->GetProperty()->GetOwnerStruct() == UUAFBindableFunctionTestObject::StaticClass())
		{
			return Handle;
		}

		TArray<TSharedRef<IDetailTreeNode>> Children;
		Node->GetChildren(Children);
		if (const TSharedPtr<IPropertyHandle> Found = FindTestValueHandle(Children))
		{
			return Found;
		}
	}
	return nullptr;
}

/** Stable, always-loaded objects to fill object arrays with (class objects resolve by path on load). */
TArray<TObjectPtr<UObject>> MakeTestObjectList()
{
	return { UObject::StaticClass(), UUAFSystem::StaticClass(), UPackage::StaticClass() };
}

/**
 * Runs InCheck once per binding source, each time with a binding to a source that holds InSource.*InMember: a variable of
 * the member's type, the member itself as a sub-property of a struct variable, and a function returning it
 * (InFunctionDefault is the return value as pin text). A conversion must give the same result for all three.
 */
template<typename MemberType>
void ForEachBindingSource(FAutomationTestBase& InTestRunner, const FUAFConversionSourceStruct& InSource, MemberType FUAFConversionSourceStruct::* InMember,
	const TCHAR* InMemberName, const TCHAR* InReturnCPPType, const TCHAR* InFunctionDefault, const TCHAR* InReturnTypeObjectPath,
	TFunctionRef<void(const TCHAR* /*SourceName*/, const FUAFPropertyBinding& /*Binding*/, FUAFAssetInstance& /*Instance*/)> InCheck)
{
	const FName VariableName(TEXT("Source"));
	{
		UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<MemberType>(), VariableName);
		FUAFAssetInstance Instance;
		FFixture::InitInstanceFromAsset(Instance, Asset);
		if (Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), InSource.*InMember) != EPropertyBagResult::Success)
		{
			InTestRunner.AddError(FString::Printf(TEXT("Could not set the '%s' source variable"), InMemberName));
			return;
		}
		InCheck(TEXT("variable"), MakeVariableSourceBinding(EUAFBindingSourceType::Variable, VariableName, Asset), Instance);
	}
	{
		UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<FUAFConversionSourceStruct>(), VariableName);
		FUAFAssetInstance Instance;
		FFixture::InitInstanceFromAsset(Instance, Asset);
		if (Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), InSource) != EPropertyBagResult::Success)
		{
			InTestRunner.AddError(TEXT("Could not set the source struct variable"));
			return;
		}
		InCheck(TEXT("sub-property"), MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, InMemberName), Instance);
	}
	{
		UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetSource"), InReturnCPPType, InFunctionDefault,
			InReturnTypeObjectPath ? FName(InReturnTypeObjectPath) : FName(NAME_None));
		FUAFAssetInstance Instance;
		FFixture::InitInstanceFromAsset(Instance, Asset);
		InCheck(TEXT("function"), MakeFunctionBinding(TEXT("GetSource"), Asset), Instance);
	}
}

} // anonymous namespace

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

TEST_CLASS(FBindableValueFunctionTests, "Animation.UAF.Functional")
{
	// An asset in a non-transient package, which later asset registry queries must not see
	UUAFTestCreateObjectOnTagQueryAsset* TagQueryAsset = nullptr;

	AFTER_EACH()
	{
		if (TagQueryAsset != nullptr)
		{
			TagQueryAsset->ClearFlags(RF_Public | RF_Standalone);
			TagQueryAsset->MarkAsGarbage();
			TagQueryAsset = nullptr;
		}
	}

	TEST_METHOD(FBindableFloat_FunctionBinding_ResolvesReturnValue)
	{
		TestCommandBuilder
			.Do(TEXT("Create asset, compile, and verify function binding resolves float"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));
				ASSERT_THAT(IsNotNull(Asset->GetRigVM()));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FBindableFloat Field;
				Field.SetConstantValue(0.0f);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetFloat"), Asset));

				const float Result = Field.GetValue(&Instance);
				ASSERT_THAT(IsNear(Result, 42.0f, UE_KINDA_SMALL_NUMBER));
			});
	}

	TEST_METHOD(FBindableBool_FunctionBinding_ResolvesReturnValue)
	{
		TestCommandBuilder
			.Do(TEXT("Create asset, compile, and verify function binding resolves bool"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetBool"), TEXT("bool"), TEXT("true"));
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FBindableBool Field;
				Field.SetConstantValue(false);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetBool"), Asset));

				ASSERT_THAT(IsTrue(Field.GetValue(&Instance)));
			});
	}

	TEST_METHOD(FBindableInt32_FunctionBinding_ResolvesReturnValue)
	{
		TestCommandBuilder
			.Do(TEXT("Create asset, compile, and verify function binding resolves int32"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetInt"), TEXT("int32"), TEXT("99"));
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FBindableInt32 Field;
				Field.SetConstantValue(0);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetInt"), Asset));

				ASSERT_THAT(AreEqual(99, Field.GetValue(&Instance)));
			});
	}
	TEST_METHOD(FBindableFloat_FunctionBinding_OverridesConstantValue)
	{
		TestCommandBuilder
			.Do(TEXT("Verify function binding takes precedence over ConstantValue"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FBindableFloat Field;
				Field.SetConstantValue(999.0f);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetFloat"), Asset));

				// Function result (42.0) should override ConstantValue (999.0)
				ASSERT_THAT(IsNear(Field.GetValue(&Instance), 42.0f, UE_KINDA_SMALL_NUMBER));
			});
	}

	TEST_METHOD(FBindableFloat_FunctionBinding_InvalidEventNameFallsBack)
	{
		TestCommandBuilder
			.Do(TEXT("Verify invalid function event name falls back to ConstantValue"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FBindableFloat Field;
				Field.SetConstantValue(999.0f);

				// Use a bogus event name that doesn't exist
				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromEventName(UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(TEXT("NonExistentFunction")), Asset));
				Field.SetBinding(MoveTemp(Binding));

				// Should fall back to ConstantValue since function handle is invalid
				ASSERT_THAT(IsNear(Field.GetValue(&Instance), 999.0f, UE_KINDA_SMALL_NUMBER));
			});
	}

	// TODO: Add end-to-end test for functions with input variable arguments once the test
	// infrastructure supports full instance initialization with internal wrapper variables.
	// The runtime fix (ArgIndices.Last() + >= 1) and UI filter fix (skip bIsInputVariable)
	// are validated by manual editor testing with real system functions.

	// -----------------------------------------------------------------------
	// GUID-based function reference tests
	// -----------------------------------------------------------------------

	TEST_METHOD(FBindableFloat_GuidBinding_ResolvesAfterEventNameChange)
	{
		TestCommandBuilder
			.Do(TEXT("Verify GUID-based lookup works even when EventName is stale (simulates rename)"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				// Create a GUID-based binding, then corrupt the EventName to simulate rename
				FUAFPropertyBinding Binding = MakeFunctionBindingWithGuid(TEXT("GetFloat"), Asset);
				// Override the EventName with a stale/wrong name
				FAnimNextFunctionReference StaleRef = FAnimNextFunctionReference::FromEventName(UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(TEXT("OldName")), Asset);
				// But keep the GUID from the original — build a reference with correct GUID + wrong EventName
				FRigVMGraphFunctionHeader HeaderWithStaleEvent;
				HeaderWithStaleEvent.Name = TEXT("OldName"); // wrong name
				HeaderWithStaleEvent.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), UUAFTestBlueprintLibrary::GetFunctionGuid(Asset, TEXT("GetFloat")));
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(HeaderWithStaleEvent, Asset));

				FBindableFloat Field;
				Field.SetConstantValue(0.0f);
				Field.SetBinding(MoveTemp(Binding));

				// GUID lookup should find the function even though EventName is wrong
				ASSERT_THAT(IsNear(Field.GetValue(&Instance), 42.0f, UE_KINDA_SMALL_NUMBER));
			});
	}

	TEST_METHOD(FBindableFloat_EventNameFallback_WorksWithoutGuid)
	{
		TestCommandBuilder
			.Do(TEXT("Verify EventName fallback works when GUID is invalid (backward compat)"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				// Create binding with EventName only (no GUID) — simulates old serialized data
				FBindableFloat Field;
				Field.SetConstantValue(0.0f);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetFloat"), Asset));

				// Should resolve via EventName fallback
				ASSERT_THAT(IsNear(Field.GetValue(&Instance), 42.0f, UE_KINDA_SMALL_NUMBER));
			});
	}

	// -----------------------------------------------------------------------
	// Stale variant Guid re-stamp tests (UE-387884)
	// -----------------------------------------------------------------------

	TEST_METHOD(ResolveFunctionHeader_VariantGuidReference_Resolves)
	{
		TestCommandBuilder
			.Do(TEXT("A reference holding the legacy variant Guid still resolves to the function header"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid != Header.LibraryPointer.GetGuid()));

				const FAnimNextFunctionReference StaleReference = MakeStaleVariantGuidReference(Header, Asset);
				const FRigVMGraphFunctionHeader ResolvedHeader = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(StaleReference);
				ASSERT_THAT(IsTrue(ResolvedHeader.IsValid()));
				ASSERT_THAT(AreEqual(FName(TEXT("GetFloat")), ResolvedHeader.Name));
			});
	}

	TEST_METHOD(ReStampStaleFunctionReferenceGuid_VariantGuid_ReStampsToIdentityGuid)
	{
		TestCommandBuilder
			.Do(TEXT("Re-stamping rewrites a legacy variant Guid to the identity Guid, exactly once"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid.IsValid()));

				FAnimNextFunctionReference Reference = MakeStaleVariantGuidReference(Header, Asset);
				ASSERT_THAT(AreEqual(Header.Variant.Guid, Reference.GetFunctionGuid()));

				ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::ReStampStaleFunctionReferenceGuid(Reference)));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), Reference.GetFunctionGuid()));

				// Idempotent: a second pass reports no change and keeps the identity Guid
				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::ReStampStaleFunctionReferenceGuid(Reference)));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), Reference.GetFunctionGuid()));
			});
	}

	TEST_METHOD(ReStampStaleFunctionReferenceGuid_IdentityOrUnknownGuid_IsUntouched)
	{
		TestCommandBuilder
			.Do(TEXT("Re-stamping leaves identity-Guid and unknown-Guid references alone"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));

				FAnimNextFunctionReference IdentityReference = FAnimNextFunctionReference::FromHeader(Header, Asset);
				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::ReStampStaleFunctionReferenceGuid(IdentityReference)));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), IdentityReference.GetFunctionGuid()));

				FRigVMGraphFunctionHeader UnknownHeader = Header;
				const FGuid UnknownGuid = FGuid::NewGuid();
				UnknownHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), UnknownGuid);
				FAnimNextFunctionReference UnknownReference = FAnimNextFunctionReference::FromHeader(UnknownHeader, Asset);
				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::ReStampStaleFunctionReferenceGuid(UnknownReference)));
				ASSERT_THAT(AreEqual(UnknownGuid, UnknownReference.GetFunctionGuid()));
			});
	}

	TEST_METHOD(ReStampStaleFunctionReferences_FixesBindingInsideBindable)
	{
		TestCommandBuilder
			.Do(TEXT("The re-stamp walk reaches a function binding held by a bindable value"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid.IsValid()));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(MakeStaleVariantGuidReference(Header, Asset));

				FBindableFloat Field;
				Field.SetConstantValue(0.0f);
				Field.SetBinding(MoveTemp(Binding));

				const int32 NumReStamped = UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(
					FBindableFloat::StaticStruct(), &Field);
				ASSERT_THAT(AreEqual(1, NumReStamped));
				ASSERT_THAT(IsNotNull(Field.GetBinding()));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), Field.GetBinding()->FunctionCall.GetFunction().GetFunctionGuid()));
			});
	}

	TEST_METHOD(ReStampStaleFunctionReferences_FixesStandaloneReferenceProperty)
	{
		TestCommandBuilder
			.Do(TEXT("The re-stamp walk reaches a bare function reference property"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid.IsValid()));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(MakeStaleVariantGuidReference(Header, Asset));

				const int32 NumReStamped = UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(
					FUAFPropertyBinding::StaticStruct(), &Binding);
				ASSERT_THAT(AreEqual(1, NumReStamped));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), Binding.FunctionCall.GetFunction().GetFunctionGuid()));
			});
	}

	TEST_METHOD(ReStampStaleFunctionReferences_FixesBakedAnimNodeDescCopy)
	{
		TestCommandBuilder
			.Do(TEXT("The re-stamp walk fixes the editable desc and its baked copy behind SkipBindingTraversal"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid.IsValid()));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(MakeStaleVariantGuidReference(Header, Asset));

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base;
				Base.InitializeAs<UE::UAF::FUAFTwoWayBlendDesc>();
				Base.GetMutable<UE::UAF::FUAFTwoWayBlendDesc>().Alpha.SetBinding(MoveTemp(Binding));

				UE::UAF::FUAFAnimNodeDescEx DescEx;
				DescEx.SetBase(Base);

				// SetBase bakes a copy of the desc tree; both copies carry the stale Guid at this point
				const UE::UAF::FUAFTwoWayBlendDesc* BakedDesc = DescEx.Get().GetPtr<UE::UAF::FUAFTwoWayBlendDesc>();
				ASSERT_THAT(IsNotNull(BakedDesc));
				ASSERT_THAT(IsNotNull(BakedDesc->Alpha.GetBinding()));
				ASSERT_THAT(AreEqual(Header.Variant.Guid, BakedDesc->Alpha.GetBinding()->FunctionCall.GetFunction().GetFunctionGuid()));

				const int32 NumReStamped = UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct(), &DescEx);
				ASSERT_THAT(AreEqual(2, NumReStamped));

				const UE::UAF::FUAFTwoWayBlendDesc* BaseDesc = DescEx.GetBase().GetPtr<UE::UAF::FUAFTwoWayBlendDesc>();
				ASSERT_THAT(IsNotNull(BaseDesc));
				ASSERT_THAT(IsNotNull(BaseDesc->Alpha.GetBinding()));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), BaseDesc->Alpha.GetBinding()->FunctionCall.GetFunction().GetFunctionGuid()));

				BakedDesc = DescEx.Get().GetPtr<UE::UAF::FUAFTwoWayBlendDesc>();
				ASSERT_THAT(IsNotNull(BakedDesc));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), BakedDesc->Alpha.GetBinding()->FunctionCall.GetFunction().GetFunctionGuid()));
			});
	}

	TEST_METHOD(ReStampStaleFunctionReferences_FixesCallFunctionNode)
	{
		TestCommandBuilder
			.Do(TEXT("The re-stamp walk reaches the function call of a call function node and its baked copy"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));
				ASSERT_THAT(IsTrue(Header.Variant.Guid.IsValid()));

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base;
				Base.InitializeAs<UE::UAF::FUAFCallFunctionNodeDesc>();
				Base.GetMutable<UE::UAF::FUAFCallFunctionNodeDesc>().FunctionCall = FUAFFunctionCall(MakeStaleVariantGuidReference(Header, Asset));

				UE::UAF::FUAFAnimNodeDescEx DescEx;
				DescEx.SetBase(Base);

				const int32 NumReStamped = UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct(), &DescEx);
				ASSERT_THAT(AreEqual(2, NumReStamped));

				const UE::UAF::FUAFCallFunctionNodeDesc* BaseDesc = DescEx.GetBase().GetPtr<UE::UAF::FUAFCallFunctionNodeDesc>();
				ASSERT_THAT(IsNotNull(BaseDesc));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), BaseDesc->FunctionCall.GetFunction().GetFunctionGuid()));

				const UE::UAF::FUAFCallFunctionNodeDesc* BakedDesc = DescEx.Get().GetPtr<UE::UAF::FUAFCallFunctionNodeDesc>();
				ASSERT_THAT(IsNotNull(BakedDesc));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), BakedDesc->FunctionCall.GetFunction().GetFunctionGuid()));
			});
	}

	// Regression coverage for UE-399569: a reference with no owning asset resolves through the asset registry, which
	// calls GetAssetRegistryTags on in-memory assets. A Control Rig node desc creates a UObject there, so the on-load
	// re-stamp must not walk the sub-objects of the asset while it holds the UObject hash lock.
	TEST_METHOD(ReStampStaleFunctionReferencesOnLoad_AssetRegistryQueryCreatesObject_DoesNotCrash)
	{
		TestCommandBuilder
			.Do(TEXT("The on-load re-stamp of a sub-object tolerates an asset registry query that creates a UObject"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(
					TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				ASSERT_THAT(IsNotNull(Asset));

				const FRigVMGraphFunctionHeader Header = ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));

				UUAFTestFunctionReferenceHolder* Holder = NewObject<UUAFTestFunctionReferenceHolder>(Asset);
				Holder->Reference = MakeStaleVariantGuidReference(Header, nullptr);
				ASSERT_THAT(IsFalse(Holder->Reference.IsNone()));

				// The asset registry only queries the tags of public objects that live in a non-transient package
				UPackage* TagQueryPackage = CreatePackage(TEXT("/Temp/UAFTests/ReStampTagQueryAsset"));
				TagQueryAsset = NewObject<UUAFTestCreateObjectOnTagQueryAsset>(TagQueryPackage, NAME_None, RF_Public | RF_Standalone);
				ASSERT_THAT(IsTrue(TagQueryAsset->IsAsset()));

				UUAFTestBlueprintLibrary::ReStampStaleFunctionReferencesOnLoad(Asset);

				ASSERT_THAT(IsTrue(TagQueryAsset->NumObjectsCreated > 0));
			});
	}

	// -----------------------------------------------------------------------
	// Return type compatibility tests
	// -----------------------------------------------------------------------

	TEST_METHOD(ReturnTypeCompatibility_FloatToFloat_IsCompatible)
	{
		TestCommandBuilder
			.Do(TEXT("float return → FBindableFloat is compatible"), [&]()
			{
				const FAnimNextParamType FloatType = FAnimNextParamType::GetType<float>();
				ASSERT_THAT(IsTrue(IsReturnTypeCompatible(FloatType, TEXT("float"))));
			});
	}

	TEST_METHOD(ReturnTypeCompatibility_DoubleToFloat_IsCompatible)
	{
		TestCommandBuilder
			.Do(TEXT("double return → FBindableFloat is compatible (demotion)"), [&]()
			{
				const FAnimNextParamType FloatType = FAnimNextParamType::GetType<float>();
				ASSERT_THAT(IsTrue(IsReturnTypeCompatible(FloatType, TEXT("double"))));
			});
	}

	TEST_METHOD(ReturnTypeCompatibility_FloatToDouble_IsCompatible)
	{
		TestCommandBuilder
			.Do(TEXT("float return → FBindableDouble is compatible (promotion)"), [&]()
			{
				const FAnimNextParamType DoubleType = FAnimNextParamType::GetType<double>();
				ASSERT_THAT(IsTrue(IsReturnTypeCompatible(DoubleType, TEXT("float"))));
			});
	}

	TEST_METHOD(ReturnTypeCompatibility_BoolToBool_IsCompatible)
	{
		TestCommandBuilder
			.Do(TEXT("bool return → FBindableBool is compatible"), [&]()
			{
				const FAnimNextParamType BoolType = FAnimNextParamType::GetType<bool>();
				ASSERT_THAT(IsTrue(IsReturnTypeCompatible(BoolType, TEXT("bool"))));
			});
	}

	TEST_METHOD(ReturnTypeCompatibility_QuatToFloat_IsIncompatible)
	{
		TestCommandBuilder
			.Do(TEXT("FQuat return → FBindableFloat is incompatible"), [&]()
			{
				const FAnimNextParamType FloatType = FAnimNextParamType::GetType<float>();
				ASSERT_THAT(IsFalse(IsReturnTypeCompatible(FloatType, TEXT("FQuat"), TBaseStructure<FQuat>::Get())));
			});
	}

	TEST_METHOD(ReturnTypeCompatibility_VectorToFloat_IsIncompatible)
	{
		TestCommandBuilder
			.Do(TEXT("FVector return → FBindableFloat is incompatible"), [&]()
			{
				const FAnimNextParamType FloatType = FAnimNextParamType::GetType<float>();
				ASSERT_THAT(IsFalse(IsReturnTypeCompatible(FloatType, TEXT("FVector"), TBaseStructure<FVector>::Get())));
			});
	}

	// A native Input struct gets no variable container.
	// The dispatch must still reach a function on an asset that references the struct.
	TEST_METHOD(FunctionBinding_CrossAssetIntoInputStructReferencer_Dispatches)
	{
		TestCommandBuilder.Do(TEXT("A function on a shared variable asset that references an Input struct resolves from another asset's instance"), [this]()
		{
			UUAFSharedVariables* Callee = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass()));
			UUAFRigVMAssetEditorData* CalleeEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Callee);
			ASSERT_THAT(IsNotNull(CalleeEditorData->AddSharedVariablesStruct(FUAFTestNativeInputSharedVariables::StaticStruct(), false, false)));
			URigVMLibraryNode* FuncNode = UAFTestsUtilities::AddFunctionNode(Callee, TEXT("GetFloat"));
			UAFTestsUtilities::AddPin(Callee, FuncNode, ERigVMPinDirection::Output, TEXT("ReturnValue"), TEXT("float"), NAME_None, TEXT("42.0"));
			UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Callee, TEXT("GetFloat"));

			// GetNativeInput returns the Input struct member through a getter linked straight to the return
			URigVMLibraryNode* ReadNode = UAFTestsUtilities::AddFunctionNode(Callee, TEXT("GetNativeInput"));
			UAFTestsUtilities::AddPin(Callee, ReadNode, ERigVMPinDirection::Output, TEXT("ReturnValue"), TEXT("float"), NAME_None, TEXT("-1.0"));
			UEdGraph* ReadEdGraph = Cast<UEdGraph>(CastChecked<IRigVMClientHost>(CalleeEditorData)->GetEditorObjectForRigVMGraph(ReadNode->GetContainedGraph()));
			TArray<UEdGraphPin*> FromPins;
			const URigVMEdGraphNode* GetterEdNode = Cast<URigVMEdGraphNode>(UAFTestsUtilities::AddVariableNode(ReadEdGraph, FUAFTestNativeInputSharedVariables::StaticStruct(),
				GET_MEMBER_NAME_STRING_CHECKED(FUAFTestNativeInputSharedVariables, NativeInput), FAnimNextParamType::GetType<float>(),
				FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f::ZeroVector));
			ASSERT_THAT(IsNotNull(GetterEdNode));
			URigVMController* ReadController = UUAFRigVMAssetLibrary::GetController(Callee, ReadNode->GetContainedGraph());
			ASSERT_THAT(IsTrue(ReadController->AddLink(GetterEdNode->GetModelNode()->FindPin(TEXT("Value")), ReadNode->GetReturnNode()->FindPin(TEXT("ReturnValue")))));
			UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Callee, TEXT("GetNativeInput"));
			UUAFRigVMAssetLibrary::RecompileVM(Callee);

			UUAFSystem* Caller = CreateEmptySystemAsset();
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Caller, Callee)));
			UUAFRigVMAssetLibrary::RecompileVM(Caller);

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Caller);

			FBindableFloat Field;
			Field.SetConstantValue(0.0f);
			Field.SetBinding(MakeFunctionBinding(TEXT("GetFloat"), Callee));
			ASSERT_THAT(IsNear(Field.GetValue(&Instance), 42.0f, UE_KINDA_SMALL_NUMBER));

			FBindableFloat InputField;
			InputField.SetConstantValue(0.0f);
			InputField.SetBinding(MakeFunctionBinding(TEXT("GetNativeInput"), Callee));
			[[maybe_unused]] const float NativeInput = InputField.GetValue(&Instance);

			// @TODO: We don't try to read the value in a function. Just validate that it compiles / dispatches.
			// There currently is an issue where pure reads like the ones a test here would use get elided out.
			// Once fixed, GetNativeInput returns the native default. This only happens now for direct read->returns.
			// ASSERT_THAT(IsNear(NativeInput, 4.0f, UE_KINDA_SMALL_NUMBER));
		});
	}

	TEST_METHOD(FunctionArguments_LiteralArgument_Dispatches)
	{
		TestCommandBuilder.Do(TEXT("A constant argument reaches the function"), [this]()
		{
			// MeetsLOD returns whether LODThreshold is greater than 4
			UUAFSystem* Asset = CreateAssetWithMeetsLODFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableBool Field;
			Field.SetConstantValue(false);
			Field.SetBinding(MakeFunctionBinding("MeetsLOD", Asset, { MakeArgument("LODThreshold", FBindableInt32(7)) }));
			ASSERT_THAT(IsTrue(Field.GetValue(&Instance)));

			Field.SetConstantValue(true);
			Field.SetBinding(MakeFunctionBinding("MeetsLOD", Asset, { MakeArgument("LODThreshold", FBindableInt32(2)) }));
			ASSERT_THAT(IsFalse(Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_BoundArgument_Dispatches)
	{
		TestCommandBuilder.Do(TEXT("An argument bound to another function resolves before the outer call"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithMeetsLODFunction();
			ASSERT_THAT(IsNotNull(Asset));

			URigVMLibraryNode* ThresholdNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("GetThreshold"));
			UAFTestsUtilities::AddPin(Asset, ThresholdNode, ERigVMPinDirection::Output,
				TEXT("ReturnValue"), TEXT("int32"), NAME_None, TEXT("5"));
			UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, TEXT("GetThreshold"));
			UUAFRigVMAssetLibrary::RecompileVM(Asset);

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableInt32 Threshold(0);
			Threshold.SetBinding(MakeFunctionBinding("GetThreshold", Asset));

			FBindableBool Field;
			Field.SetConstantValue(false);
			Field.SetBinding(MakeFunctionBinding("MeetsLOD", Asset, { MakeArgument("LODThreshold", Threshold) }));
			ASSERT_THAT(IsTrue(Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_MatchInputsByName)
	{
		TestCommandBuilder.Do(TEXT("Arguments reach the input with their name, whatever order the call lists them in"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableInt32 Field(-1);
			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(7)), MakeArgument("Second", FBindableInt32(11)) }));
			ASSERT_THAT(AreEqual(11, Field.GetValue(&Instance)));

			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("Second", FBindableInt32(11)), MakeArgument("First", FBindableInt32(7)) }));
			ASSERT_THAT(AreEqual(11, Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_NestedCallKeepsOuterInputs)
	{
		TestCommandBuilder.Do(TEXT("An argument that calls the same function does not change the inputs the outer call has already resolved"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableInt32 Inner(-1);
			Inner.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(0)), MakeArgument("Second", FBindableInt32(100)) }));

			// Second is resolved first, then resolving First calls GetInput again, which writes 100 into the storage of Second
			FBindableInt32 Field(-1);
			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("Second", FBindableInt32(7)), MakeArgument("First", Inner) }));
			ASSERT_THAT(AreEqual(7, Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_MismatchedArguments_FallBackToConstant)
	{
		TestCommandBuilder.Do(TEXT("A call whose arguments don't match the function's inputs fails and reports why"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableInt32 Field(-1);

			// A binding made before the function had inputs passes none
			Field.SetBinding(MakeFunctionBinding("GetInput", Asset));
			TestRunner->AddExpectedError(TEXT("'GetInput' declares 2 inputs but 0 were passed"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(AreEqual(-1, Field.GetValue(&Instance)));

			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("Second", FBindableInt32(11)) }));
			TestRunner->AddExpectedError(TEXT("'GetInput' declares 2 inputs but 1 were passed"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(AreEqual(-1, Field.GetValue(&Instance)));

			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(7)), MakeArgument("Third", FBindableInt32(11)) }));
			TestRunner->AddExpectedError(TEXT("'GetInput.Third' passed but function declares no such argument"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(AreEqual(-1, Field.GetValue(&Instance)));

			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(7)), MakeArgument("First", FBindableInt32(11)) }));
			TestRunner->AddExpectedError(TEXT("'GetInput.First' passed more than once"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(AreEqual(-1, Field.GetValue(&Instance)));

			Field.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(7)), MakeArgument("ReturnValue", FBindableInt32(11)) }));
			TestRunner->AddExpectedError(TEXT("'GetInput.ReturnValue' passed as input but function declares it as output"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(AreEqual(-1, Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_VariableArgument_ReadsCaller)
	{
		TestCommandBuilder.Do(TEXT("An argument bound to a variable reads the calling instance, and falls back to its own constant"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("int32"), TEXT("0"));
			ASSERT_THAT(IsNotNull(Asset));
			UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<int32>(), TEXT("CallerValue"));
			UUAFRigVMAssetLibrary::RecompileVM(Asset);

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);
			ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName("CallerValue", Asset), 42) == EPropertyBagResult::Success));

			FBindableInt32 Argument(19);
			Argument.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, "CallerValue", Asset));
			FBindableInt32 Field(-1);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Argument) }));
			ASSERT_THAT(AreEqual(42, Field.GetValue(&Instance)));

			// A binding with no variable can't resolve
			Argument.SetBinding(FUAFPropertyBinding());
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Argument) }));
			ASSERT_THAT(AreEqual(19, Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_NestingPastLimit_FailsEveryCall)
	{
		TestCommandBuilder.Do(TEXT("Nesting up to the limit works, and one more call makes the whole evaluation fall back"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("int32"), TEXT("0"));
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableInt32 Value(17);
			for (int32 Depth = 1; Depth <= FUAFFunctionCall::MaxCallDepth; ++Depth)
			{
				FBindableInt32 Outer(-Depth);
				Outer.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Value) }));
				Value = MoveTemp(Outer);
				ASSERT_THAT(AreEqual(17, Value.GetValue(&Instance)));
			}

			FBindableInt32 TooDeep(-100);
			TooDeep.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Value) }));
			TestRunner->AddExpectedError(FString::Printf(TEXT("nests function calls more than %d deep"), FUAFFunctionCall::MaxCallDepth), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(AreEqual(-100, TooDeep.GetValue(&Instance)));

			// The next evaluation starts again from the top
			ASSERT_THAT(AreEqual(17, Value.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_StructArgument_Dispatches)
	{
		TestCommandBuilder.Do(TEXT("A struct argument that owns memory is copied into the function and back out"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("FUAFBindableArgumentTestStruct"), TEXT("()"), FUAFBindableArgumentTestStruct::StaticStruct());
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FUAFBindableArgumentTestStruct Input;
			Input.Text = TEXT("argument");
			Input.Number = 23;

			FBindableStruct Field(FUAFBindableArgumentTestStruct::StaticStruct());
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableStruct(Input)) }));

			FUAFBindableArgumentTestStruct Result;
			Result.Text = TEXT("previous destination");
			Field.GetValue(&Instance, Result);
			ASSERT_THAT(AreEqual(FString(TEXT("argument")), Result.Text));
			ASSERT_THAT(AreEqual(23, Result.Number));
		});
	}

	TEST_METHOD(FunctionArguments_MismatchedStructArgument_FallsBackToConstant)
	{
		TestCommandBuilder.Do(TEXT("A struct argument that isn't of the input's struct type fails the call instead of passing a default value"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("FUAFBindableArgumentTestStruct"), TEXT("()"), FUAFBindableArgumentTestStruct::StaticStruct());
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FUAFBindableArgumentTestStruct Fallback;
			Fallback.Text = TEXT("fallback");
			FBindableStruct Field(Fallback);

			TestRunner->AddExpectedError(TEXT("input copy-in failed for 'Identity.Input'"), EAutomationExpectedErrorFlags::Contains, 1);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableStruct(FVector(1.0, 2.0, 3.0))) }));
			FUAFBindableArgumentTestStruct Result;
			Field.GetValue(&Instance, Result);
			ASSERT_THAT(AreEqual(FString(TEXT("fallback")), Result.Text));

			// An argument with no struct type can't show that it matches the input
			TestRunner->AddExpectedError(TEXT("argument 'Input' has no struct type"), EAutomationExpectedErrorFlags::Contains, 1);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableStruct()) }));
			Result.Text = TEXT("previous destination");
			Field.GetValue(&Instance, Result);
			ASSERT_THAT(AreEqual(FString(TEXT("fallback")), Result.Text));
		});
	}

	TEST_METHOD(FunctionArguments_StructArgument_ReachesABaseInput)
	{
		TestCommandBuilder.Do(TEXT("A struct argument reaches an input of its base struct, and an argument of a base struct doesn't reach an input of a derived struct"), [this]()
		{
			// The derived struct is larger than its base, so copying it whole into the base would write past the end
			UScriptStruct* BaseStruct = FUAFArrayBindingSourceStruct::StaticStruct();
			UUAFSystem* BaseAsset = CreateAssetWithIdentityFunction(BaseStruct->GetStructCPPName(), TEXT("()"), BaseStruct);
			ASSERT_THAT(IsNotNull(BaseAsset));

			FUAFAssetInstance BaseInstance;
			FFixture::InitInstanceFromAsset(BaseInstance, BaseAsset);

			FUAFDerivedArrayBindingSourceStruct Derived;
			Derived.Floats = { 1.f, 2.f };
			Derived.ExtraFloats = { 3.f };
			FBindableStruct BaseField(BaseStruct);
			BaseField.SetBinding(MakeFunctionBinding("Identity", BaseAsset, { MakeArgument("Input", FBindableStruct(Derived)) }));

			FUAFArrayBindingSourceStruct BaseResult;
			BaseField.GetValue(&BaseInstance, BaseResult);
			ASSERT_THAT(IsTrue(BaseResult.Floats == TArray<float>{ 1.f, 2.f }));

			UScriptStruct* DerivedStruct = FUAFDerivedArrayBindingSourceStruct::StaticStruct();
			UUAFSystem* DerivedAsset = CreateAssetWithIdentityFunction(DerivedStruct->GetStructCPPName(), TEXT("()"), DerivedStruct);
			ASSERT_THAT(IsNotNull(DerivedAsset));

			FUAFAssetInstance DerivedInstance;
			FFixture::InitInstanceFromAsset(DerivedInstance, DerivedAsset);

			FUAFArrayBindingSourceStruct Base;
			Base.Floats = { 1.f, 2.f };
			FUAFDerivedArrayBindingSourceStruct Fallback;
			Fallback.Floats = { 99.f };
			FBindableStruct DerivedField(Fallback);
			DerivedField.SetBinding(MakeFunctionBinding("Identity", DerivedAsset, { MakeArgument("Input", FBindableStruct(Base)) }));

			TestRunner->AddExpectedError(TEXT("input copy-in failed for 'Identity.Input'"), EAutomationExpectedErrorFlags::Contains, 1);
			FUAFDerivedArrayBindingSourceStruct DerivedResult;
			DerivedField.GetValue(&DerivedInstance, DerivedResult);
			ASSERT_THAT(IsTrue(DerivedResult.Floats == TArray<float>{ 99.f }));
		});
	}

	TEST_METHOD(FunctionArguments_StructArgument_DestroysItsScratchValue)
	{
		TestCommandBuilder.Do(TEXT("A struct argument's scratch value is destroyed after every call"), [this]()
		{
			UScriptStruct* Struct = FUAFLiveCountTestStruct::StaticStruct();
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(Struct->GetStructCPPName(), TEXT("()"), Struct);
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FUAFLiveCountTestStruct Input;
			Input.Value = 7;
			FBindableStruct Field(Struct);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableStruct(Input)) }));

			// The first call may set up memory that lives on, so only a later call is counted
			FUAFLiveCountTestStruct Result;
			Field.GetValue(&Instance, Result);
			const int32 NumLiveBefore = FUAFLiveCountTestStruct::NumLive;
			Field.GetValue(&Instance, Result);
			ASSERT_THAT(AreEqual(NumLiveBefore, FUAFLiveCountTestStruct::NumLive));
			ASSERT_THAT(AreEqual(7, Result.Value));
		});
	}

	TEST_METHOD(FunctionArguments_NumericArgument_Converts)
	{
		TestCommandBuilder.Do(TEXT("A numeric argument converts to the input's numeric type, as a variable's value would"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("float"), TEXT("0.0"));
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableFloat Field(-1.0f);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableInt32(3)) }));
			ASSERT_THAT(IsNear(Field.GetValue(&Instance), 3.0f, UE_KINDA_SMALL_NUMBER));
		});
	}

	TEST_METHOD(FunctionArguments_ObjectArgument_ChecksTheObjectsClass)
	{
		TestCommandBuilder.Do(TEXT("An object argument reaches an input of a derived class when the object it references is of that class"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("TObjectPtr<UUAFSystem>"), FString(), UUAFSystem::StaticClass());
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			// FBindableObject holds a plain UObject, so passing it to a UUAFSystem input is a downcast
			UUAFSystem* System = GetMutableDefault<UUAFSystem>();
			FBindableObject Field;
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableObject(System)) }));
			ASSERT_THAT(IsTrue(Field.GetValue(&Instance) == System));

			TestRunner->AddExpectedError(TEXT("can't convert to"), EAutomationExpectedErrorFlags::Contains, 1);
			TestRunner->AddExpectedError(TEXT("input copy-in failed for 'Identity.Input'"), EAutomationExpectedErrorFlags::Contains, 1);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableObject(GetTransientPackage())) }));
			ASSERT_THAT(IsNull(Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(FunctionArguments_EnumArgument_MatchesItsEnum)
	{
		TestCommandBuilder.Do(TEXT("An enum argument reaches an input of its own enum, and an argument of another enum doesn't"), [this]()
		{
			const UEnum* Enum = StaticEnum<EAnimNextModuleInitMethod>();
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(RigVMTypeUtils::CPPTypeFromEnum(Enum), TEXT("None"), Enum);
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableEnum Field(EAnimNextModuleInitMethod::None);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableEnum(EAnimNextModuleInitMethod::InitializeAndRun)) }));
			ASSERT_THAT(IsTrue(Field.GetValue<EAnimNextModuleInitMethod>(&Instance) == EAnimNextModuleInitMethod::InitializeAndRun));

			TestRunner->AddExpectedError(TEXT("input copy-in failed for 'Identity.Input'"), EAutomationExpectedErrorFlags::Contains, 1);
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableEnum(ERigVMPinDirection::Output)) }));
			ASSERT_THAT(IsTrue(Field.GetValue<EAnimNextModuleInitMethod>(&Instance) == EAnimNextModuleInitMethod::None));
		});
	}

	TEST_METHOD(FunctionArguments_ContainerArgument_Converts)
	{
		TestCommandBuilder.Do(TEXT("A container argument converts to the input's container type, as a variable's value would"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("TArray<double>"), TEXT("()"));
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FBindableContainer Argument = FBindableContainer::Make<TArray<float>>();
			Argument.SetConstantValue(TArray<float>{ 1.0f, 2.0f });

			FBindableContainer Field = FBindableContainer::Make<TArray<double>>();
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Argument) }));
			ASSERT_THAT(IsTrue(Field.GetValue<TArray<double>>(&Instance) == TArray<double>{ 1.0, 2.0 }));
		});
	}

	TEST_METHOD(FunctionArguments_NestedStructCallKeepsInnerResult)
	{
		TestCommandBuilder.Do(TEXT("A struct argument that calls the same function passes the inner result to the outer call"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("FUAFBindableArgumentTestStruct"), TEXT("()"), FUAFBindableArgumentTestStruct::StaticStruct());
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			FUAFBindableArgumentTestStruct InnerInput;
			InnerInput.Text = TEXT("inner input");
			InnerInput.Number = 41;

			FUAFBindableArgumentTestStruct MiddleFallback;
			MiddleFallback.Text = TEXT("middle fallback");
			FBindableStruct Middle(MiddleFallback);
			Middle.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableStruct(InnerInput)) }));

			FBindableStruct Field(FUAFBindableArgumentTestStruct::StaticStruct());
			Field.SetBinding(MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Middle) }));

			FUAFBindableArgumentTestStruct Result;
			Field.GetValue(&Instance, Result);
			ASSERT_THAT(AreEqual(FString(TEXT("inner input")), Result.Text));
			ASSERT_THAT(AreEqual(41, Result.Number));
		});
	}

	TEST_METHOD(FunctionArguments_SurviveTextAndBinaryRoundTrip)
	{
		TestCommandBuilder.Do(TEXT("Nested arguments survive text export and import, and binary serialization"), [this]()
		{
			const FAnimNextFunctionReference Reference = MakeUncalledFunctionReference();

			// A name holding struct text and quotes, so the import must not end the nested value early
			const FBindableName Label(FName(TEXT("quoted \"(__Binding=())\" value")));
			FBindableInt32 Nested(5);
			Nested.SetBinding(MakeFunctionBinding(Reference, { MakeArgument("Label", Label) }));

			FBindableBool Source;
			Source.SetBinding(MakeFunctionBinding(Reference, { MakeArgument("Nested", Nested), MakeArgument("Number", FBindableInt32(37)) }));

			// Proves that the comparisons below can see an argument's value
			FBindableBool Different;
			Different.SetBinding(MakeFunctionBinding(Reference, { MakeArgument("Nested", Nested), MakeArgument("Number", FBindableInt32(99)) }));
			ASSERT_THAT(IsFalse(FBindableBool::StaticStruct()->CompareScriptStruct(&Source, &Different, PPF_None)));

			// Passing the value as its own defaults exports every member
			FString Text;
			FBindableBool::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr);
			Text += TEXT(",Sibling=(ConstantValue=True)");
			FBindableBool Imported;
			const TCHAR* End = FBindableBool::StaticStruct()->ImportText(*Text, &Imported, nullptr, PPF_None, GLog, TEXT("FBindableBool"));
			ASSERT_THAT(IsNotNull(End));
			ASSERT_THAT(IsTrue(FString(End).StartsWith(TEXT(",Sibling="))));
			ASSERT_THAT(IsTrue(FBindableBool::StaticStruct()->CompareScriptStruct(&Source, &Imported, PPF_None)));

			TArray<uint8> Bytes;
			FMemoryWriter MemoryWriter(Bytes);
			FObjectAndNameAsStringProxyArchive Writer(MemoryWriter, false);
			FBindableBool::StaticStruct()->SerializeItem(Writer, &Source, nullptr);

			FBindableBool Loaded;
			FMemoryReader MemoryReader(Bytes);
			FObjectAndNameAsStringProxyArchive Reader(MemoryReader, false);
			FBindableBool::StaticStruct()->SerializeItem(Reader, &Loaded, nullptr);
			ASSERT_THAT(IsTrue(FBindableBool::StaticStruct()->CompareScriptStruct(&Source, &Loaded, PPF_None)));
		});
	}

	TEST_METHOD(FunctionArguments_GCKeepsNestedObjectAlive)
	{
		TestCommandBuilder.Do(TEXT("Reference collection reaches an object held only by a nested argument"), [this]()
		{
			const FAnimNextFunctionReference Reference = MakeUncalledFunctionReference();
			TWeakObjectPtr<UObject> WeakObject;
			FBindableReferenceOwner Owner;
			{
				UObject* Object = NewObject<UUAFTestFunctionReferenceHolder>();
				WeakObject = Object;

				FBindableInt32 Nested;
				Nested.SetBinding(MakeFunctionBinding(Reference, { MakeArgument("Object", FBindableObject(Object)) }));

				FBindableBool Root;
				Root.SetBinding(MakeFunctionBinding(Reference, { MakeArgument("Nested", Nested) }));
				Owner.Value.InitializeAs<FBindableBool>(MoveTemp(Root));
			}

			CollectGarbage(RF_NoFlags);
			ASSERT_THAT(IsTrue(WeakObject.IsValid()));

			Owner.Value.Reset();
			CollectGarbage(RF_NoFlags);
			ASSERT_THAT(IsFalse(WeakObject.IsValid()));
		});
	}

	TEST_METHOD(FunctionCall_NamedArgumentsFromPropertyBag_Dispatch)
	{
		TestCommandBuilder.Do(TEXT("A call with inputs and outputs from a property bag, as a StateTree task makes, matches them by name"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			// Declared out of order, because only the names connect the bag to the function
			FInstancedPropertyBag Parameters;
			Parameters.AddProperties({
				FPropertyBagPropertyDesc("ReturnValue", EPropertyBagContainerType::None, EPropertyBagPropertyType::Int32, nullptr, CPF_OutParm),
				FPropertyBagPropertyDesc("Second", EPropertyBagPropertyType::Int32),
				FPropertyBagPropertyDesc("First", EPropertyBagPropertyType::Int32) });
			Parameters.SetValueInt32("First", 7);
			Parameters.SetValueInt32("Second", 11);

			TArray<UE::UAF::FFunctionArg, TInlineAllocator<8>> Inputs;
			TArray<UE::UAF::FFunctionArg, TInlineAllocator<8>> Outputs;
			ASSERT_THAT(IsTrue(UE::UAF::FFunctionArg::BuildFromBag(Parameters, Inputs, Outputs)));

			const FAnimNextFunctionReference Function = MakeFunctionBinding("GetInput", Asset).FunctionCall.GetFunction();
			FUAFRigVMComponent& Component = Instance.GetOrAddComponent<FUAFRigVMComponent>();
			ASSERT_THAT(IsTrue(Component.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(Function, Inputs, Outputs))));
			ASSERT_THAT(AreEqual(11, Parameters.GetValueInt32("ReturnValue").GetValue()));
		});
	}

	TEST_METHOD(FunctionCall_PassingNothing_RunsOnStoredInputs)
	{
		TestCommandBuilder.Do(TEXT("A call that passes no inputs and no outputs runs a function that has inputs, with whatever its input storage holds"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithStoreInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			const FAnimNextFunctionReference Function = MakeFunctionBinding("StoreInput", Asset).FunctionCall.GetFunction();
			const FAnimNextVariableReference Stored = FAnimNextVariableReference::FromName("Stored", Asset);
			FUAFRigVMComponent& Component = Instance.GetOrAddComponent<FUAFRigVMComponent>();
			int32 StoredValue = 0;

			// Leaves 7 in the input storage
			int32 InputValue = 7;
			const UE::UAF::FFunctionArg Input = UE::UAF::FFunctionArg::NamedArgument("Input", &InputValue, sizeof(InputValue));
			ASSERT_THAT(IsTrue(Component.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(Function, MakeArrayView(&Input, 1), {}))));
			ASSERT_THAT(IsTrue(Instance.GetVariable(Stored, StoredValue) == EPropertyBagResult::Success));
			ASSERT_THAT(AreEqual(7, StoredValue));

			// The UAFAnimGraph call function trait makes this call
			ASSERT_THAT(IsTrue(Instance.SetVariable(Stored, -1) == EPropertyBagResult::Success));
			ASSERT_THAT(IsTrue(Component.CallFunction(UE::UAF::FFunctionCall::VoidFunctionCall(Function))));
			ASSERT_THAT(IsTrue(Instance.GetVariable(Stored, StoredValue) == EPropertyBagResult::Success));
			ASSERT_THAT(AreEqual(7, StoredValue));

			// The call function node makes this call when it has no arguments
			ASSERT_THAT(IsTrue(Instance.SetVariable(Stored, -1) == EPropertyBagResult::Success));
			ASSERT_THAT(IsTrue(FUAFFunctionCall(Function).Call(Instance, Component, {})));
			ASSERT_THAT(IsTrue(Instance.GetVariable(Stored, StoredValue) == EPropertyBagResult::Success));
			ASSERT_THAT(AreEqual(7, StoredValue));
		});
	}

	TEST_METHOD(FunctionCall_MismatchedOutputs_Fail)
	{
		TestCommandBuilder.Do(TEXT("A call whose outputs don't match the function's outputs fails and reports why"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			const FAnimNextFunctionReference Function = MakeFunctionBinding("GetInput", Asset).FunctionCall.GetFunction();
			FUAFRigVMComponent& Component = Instance.GetOrAddComponent<FUAFRigVMComponent>();

			int32 First = 7;
			int32 Second = 11;
			const UE::UAF::FFunctionArg Inputs[] = {
				UE::UAF::FFunctionArg::NamedArgument("First", &First, sizeof(First)),
				UE::UAF::FFunctionArg::NamedArgument("Second", &Second, sizeof(Second)) };
			auto CallWithOutputs = [&Component, &Function, &Inputs](TArrayView<UE::UAF::FFunctionArg> InOutputs)
			{
				return Component.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(Function, MakeArrayView(Inputs), InOutputs));
			};

			int32 Output = -1;
			UE::UAF::FFunctionArg Unknown = UE::UAF::FFunctionArg::NamedArgument("Missing", &Output, sizeof(Output));
			TestRunner->AddExpectedError(TEXT("'GetInput.Missing' passed but function declares no such argument"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(IsFalse(CallWithOutputs(MakeArrayView(&Unknown, 1))));

			UE::UAF::FFunctionArg InputAsOutput = UE::UAF::FFunctionArg::NamedArgument("First", &Output, sizeof(Output));
			TestRunner->AddExpectedError(TEXT("'GetInput.First' passed as output but function declares it as input"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(IsFalse(CallWithOutputs(MakeArrayView(&InputAsOutput, 1))));

			UE::UAF::FFunctionArg Duplicates[] = {
				UE::UAF::FFunctionArg::NamedArgument("ReturnValue", &Output, sizeof(Output)),
				UE::UAF::FFunctionArg::NamedArgument("ReturnValue", &Output, sizeof(Output)) };
			TestRunner->AddExpectedError(TEXT("'GetInput.ReturnValue' passed more than once"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(IsFalse(CallWithOutputs(MakeArrayView(Duplicates))));
			ASSERT_THAT(AreEqual(-1, Output));

			// An untyped output must be the same size as the function's output
			uint8 SmallOutput = 0;
			UE::UAF::FFunctionArg TooSmall = UE::UAF::FFunctionArg::NamedArgument("ReturnValue", &SmallOutput, sizeof(SmallOutput));
			TestRunner->AddExpectedError(TEXT("can't raw-copy"), EAutomationExpectedErrorFlags::Contains, 1);
			TestRunner->AddExpectedError(TEXT("output copy-out failed for 'GetInput.ReturnValue'"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(IsFalse(CallWithOutputs(MakeArrayView(&TooSmall, 1))));
			ASSERT_THAT(IsTrue(SmallOutput == 0));
		});
	}

	TEST_METHOD(FunctionCall_SingleOutput_NeedsExactlyOneOutput)
	{
		TestCommandBuilder.Do(TEXT("A call that takes the function's only output fails when the function has no outputs or two outputs"), [this]()
		{
			int32 Output = -1;
			UE::UAF::FFunctionArg ReturnValue = UE::UAF::FFunctionArg::ReturnValue(&Output, sizeof(Output));

			// StoreInput has one input and no outputs
			UUAFSystem* StoreAsset = CreateAssetWithStoreInputFunction();
			ASSERT_THAT(IsNotNull(StoreAsset));

			FUAFAssetInstance StoreInstance;
			FFixture::InitInstanceFromAsset(StoreInstance, StoreAsset);

			int32 InputValue = 7;
			const UE::UAF::FFunctionArg Input = UE::UAF::FFunctionArg::NamedArgument("Input", &InputValue, sizeof(InputValue));
			const FAnimNextFunctionReference StoreFunction = MakeFunctionBinding("StoreInput", StoreAsset).FunctionCall.GetFunction();
			FUAFRigVMComponent& StoreComponent = StoreInstance.GetOrAddComponent<FUAFRigVMComponent>();
			TestRunner->AddExpectedError(TEXT("single-output dispatch into 'StoreInput' expects exactly one output arg"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(IsFalse(StoreComponent.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(StoreFunction, MakeArrayView(&Input, 1), MakeArrayView(&ReturnValue, 1)))));

			// The outputs are matched before the function runs, so Stored keeps its default
			int32 StoredValue = 0;
			ASSERT_THAT(IsTrue(StoreInstance.GetVariable(FAnimNextVariableReference::FromName("Stored", StoreAsset), StoredValue) == EPropertyBagResult::Success));
			ASSERT_THAT(AreEqual(-1, StoredValue));

			// GetPair has two outputs
			UUAFSystem* PairAsset = CreateAssetWithTwoOutputFunction();
			ASSERT_THAT(IsNotNull(PairAsset));

			FUAFAssetInstance PairInstance;
			FFixture::InitInstanceFromAsset(PairInstance, PairAsset);

			const FAnimNextFunctionReference PairFunction = MakeFunctionBinding("GetPair", PairAsset).FunctionCall.GetFunction();
			FUAFRigVMComponent& PairComponent = PairInstance.GetOrAddComponent<FUAFRigVMComponent>();
			TestRunner->AddExpectedError(TEXT("single-output dispatch into 'GetPair' expects exactly one output arg"), EAutomationExpectedErrorFlags::Contains, 1);
			ASSERT_THAT(IsFalse(PairComponent.CallFunction(UE::UAF::FFunctionCall::ReturnValueFunctionCall(PairFunction, ReturnValue))));
			ASSERT_THAT(AreEqual(-1, Output));
		});
	}

	TEST_METHOD(FunctionCall_ObjectOutput_KeepsClassAndSoftRules)
	{
		TestCommandBuilder.Do(TEXT("An object value reaches a class parameter only when it is a class of the parameter's meta class, and doesn't reach a soft parameter"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("TObjectPtr<UObject>"), FString(), UObject::StaticClass());
			ASSERT_THAT(IsNotNull(Asset));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);

			const FAnimNextFunctionReference Function = MakeFunctionBinding("Identity", Asset).FunctionCall.GetFunction();
			FUAFRigVMComponent& Component = Instance.GetOrAddComponent<FUAFRigVMComponent>();
			TArray<UE::UAF::FFunctionArg, TInlineAllocator<8>> Inputs;
			TArray<UE::UAF::FFunctionArg, TInlineAllocator<8>> Outputs;

			// ReturnValue holds a class of UUAFSystem, as a StateTree parameter can
			FInstancedPropertyBag Parameters;
			Parameters.AddProperties({
				FPropertyBagPropertyDesc("Input", EPropertyBagPropertyType::Object, UObject::StaticClass()),
				FPropertyBagPropertyDesc("ReturnValue", EPropertyBagContainerType::None, EPropertyBagPropertyType::Class, UUAFSystem::StaticClass(), CPF_OutParm) });
			ASSERT_THAT(IsTrue(UE::UAF::FFunctionArg::BuildFromBag(Parameters, Inputs, Outputs)));

			Parameters.SetValueObject("Input", UUAFSystem::StaticClass());
			ASSERT_THAT(IsTrue(Component.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(Function, Inputs, Outputs))));
			ASSERT_THAT(IsTrue(Parameters.GetValueClass("ReturnValue").GetValue() == UUAFSystem::StaticClass()));

			// UObject's class is a class, but not a class of UUAFSystem, so ReturnValue keeps the class from the call above
			// Each of this and the soft case below logs one conversion warning and one copy-out error
			Parameters.SetValueObject("Input", UObject::StaticClass());
			TestRunner->AddExpectedError(TEXT("can't convert to"), EAutomationExpectedErrorFlags::Contains, 2);
			TestRunner->AddExpectedError(TEXT("output copy-out failed for 'Identity.ReturnValue'"), EAutomationExpectedErrorFlags::Contains, 2);
			ASSERT_THAT(IsFalse(Component.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(Function, Inputs, Outputs))));
			ASSERT_THAT(IsTrue(Parameters.GetValueClass("ReturnValue").GetValue() == UUAFSystem::StaticClass()));

			// A soft parameter only takes a soft value, as a soft variable does
			FInstancedPropertyBag SoftParameters;
			SoftParameters.AddProperties({
				FPropertyBagPropertyDesc("Input", EPropertyBagPropertyType::Object, UObject::StaticClass()),
				FPropertyBagPropertyDesc("ReturnValue", EPropertyBagContainerType::None, EPropertyBagPropertyType::SoftObject, UObject::StaticClass(), CPF_OutParm) });
			ASSERT_THAT(IsTrue(UE::UAF::FFunctionArg::BuildFromBag(SoftParameters, Inputs, Outputs)));

			SoftParameters.SetValueObject("Input", GetTransientPackage());
			ASSERT_THAT(IsFalse(Component.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(Function, Inputs, Outputs))));
			ASSERT_THAT(IsTrue(SoftParameters.GetValueSoftPath("ReturnValue").GetValue().IsNull()));
		});
	}

	TEST_METHOD(FunctionCall_LoadsOldReferenceText)
	{
		TestCommandBuilder.Do(TEXT("A function reference saved as text before it became a function call loads into the call"), [this]()
		{
			const FAnimNextFunctionReference Reference = MakeUncalledFunctionReference();

			FString ReferenceText;
			FAnimNextFunctionReference::StaticStruct()->ExportText(ReferenceText, &Reference, nullptr, nullptr, PPF_None, nullptr);
			const FString BindingText = FString::Printf(TEXT("(SourceFunction=%s,SourceType=Function)"), *ReferenceText);

			FUAFPropertyBinding Binding;
			ASSERT_THAT(IsNotNull(FUAFPropertyBinding::StaticStruct()->ImportText(*BindingText, &Binding, nullptr, PPF_None, GLog, TEXT("FUAFPropertyBinding"))));
			ASSERT_THAT(IsTrue(Binding.SourceType == EUAFBindingSourceType::Function));
			ASSERT_THAT(IsTrue(Binding.FunctionCall.GetFunction() == Reference));
		});
	}

	TEST_METHOD(FunctionCall_LoadsOldReferenceBinary)
	{
		TestCommandBuilder.Do(TEXT("A function reference saved as tagged data before it became a function call loads into the call"), [this]()
		{
			FUAFLegacyFunctionBindingTestStruct Legacy;
			Legacy.SourceFunction = MakeUncalledFunctionReference();
			Legacy.SourceType = EUAFBindingSourceType::Function;

			TArray<uint8> Bytes;
			FMemoryWriter MemoryWriter(Bytes, /*bIsPersistent=*/true);
			FObjectAndNameAsStringProxyArchive Writer(MemoryWriter, false);
			FUAFLegacyFunctionBindingTestStruct::StaticStruct()->SerializeItem(Writer, &Legacy, nullptr);

			// SerializeItem rather than SerializeTaggedProperties, because only SerializeItem runs PostSerialize
			FUAFPropertyBinding Binding;
			FMemoryReader MemoryReader(Bytes, /*bIsPersistent=*/true);
			FObjectAndNameAsStringProxyArchive Reader(MemoryReader, false);
			FUAFPropertyBinding::StaticStruct()->SerializeItem(Reader, &Binding, nullptr);

			ASSERT_THAT(IsTrue(Binding.SourceType == EUAFBindingSourceType::Function));
			ASSERT_THAT(IsTrue(Binding.FunctionCall.GetFunction() == Legacy.SourceFunction));
		});
	}

	TEST_METHOD(FunctionCall_LoadsLegacyBindingText)
	{
		TestCommandBuilder.Do(TEXT("A function binding saved in a bindable's legacy __Binding text loads into the call"), [this]()
		{
			const FAnimNextFunctionReference Reference = MakeUncalledFunctionReference();

			FString ReferenceText;
			FAnimNextFunctionReference::StaticStruct()->ExportText(ReferenceText, &Reference, nullptr, nullptr, PPF_None, nullptr);
			const FString BindableText = FString::Printf(TEXT("(ConstantValue=True,__Binding=(SourceFunction=%s,SourceType=Function))"), *ReferenceText);

			FBindableBool Bindable;
			ASSERT_THAT(IsNotNull(FBindableBool::StaticStruct()->ImportText(*BindableText, &Bindable, nullptr, PPF_SerializedAsImportText, GLog, TEXT("FBindableBool"))));
			ASSERT_THAT(IsTrue(Bindable.GetConstantValue()));
			ASSERT_THAT(IsNotNull(Bindable.GetBinding()));
			ASSERT_THAT(IsTrue(Bindable.GetBinding()->SourceType == EUAFBindingSourceType::Function));
			ASSERT_THAT(IsTrue(Bindable.GetBinding()->FunctionCall.GetFunction() == Reference));
		});
	}
};

// The compile-time checks of a function call's arguments, and the regeneration that keeps them in step with the function's inputs.
// The arguments are built in code, so none of these tests need the details panel.
TEST_CLASS(FFunctionArgumentValidationTests, "Animation.UAF.Functional")
{
	using FBindingUtils = UE::UAF::UncookedOnly::BindingPropertyUtils;
	using FValidation = UE::UAF::UncookedOnly::BindingPropertyUtils::Validation;
	using EValidation = UE::UAF::UncookedOnly::EBindingValidationResult;

	TEST_METHOD(FunctionWithInputs_CanBind)
	{
		TestCommandBuilder.Do(TEXT("A function whose inputs all have a bindable type can be bound, and one with an IO pin or an unbindable input can't"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithMeetsLODFunction();
			ASSERT_THAT(IsNotNull(Asset));
			ASSERT_THAT(IsTrue(FValidation::CanFunctionBindToType(ResolveHeaderByName("MeetsLOD", Asset), FAnimNextParamType::GetType<bool>())));

			auto MakeHeaderWithInput = [](FName InCPPType, ERigVMPinDirection InDirection)
			{
				FRigVMGraphFunctionHeader Header;
				Header.Name = TEXT("TestFunc");

				FRigVMGraphFunctionArgument Output;
				Output.Name = TEXT("ReturnValue");
				Output.CPPType = TEXT("bool");
				Output.Direction = ERigVMPinDirection::Output;
				Header.Arguments.Add(Output);

				FRigVMGraphFunctionArgument Input;
				Input.Name = TEXT("Input");
				Input.CPPType = InCPPType;
				Input.Direction = InDirection;
				Header.Arguments.Add(Input);
				return Header;
			};

			ASSERT_THAT(IsTrue(FValidation::CanFunctionBindToType(MakeHeaderWithInput("int32", ERigVMPinDirection::Input), FAnimNextParamType::GetType<bool>())));
			ASSERT_THAT(IsTrue(FValidation::CanFunctionBindToType(MakeHeaderWithInput("TArray<float>", ERigVMPinDirection::Input), FAnimNextParamType::GetType<bool>())));
			ASSERT_THAT(IsFalse(FValidation::CanFunctionBindToType(MakeHeaderWithInput("int32", ERigVMPinDirection::IO), FAnimNextParamType::GetType<bool>())));
			ASSERT_THAT(IsFalse(FValidation::CanFunctionBindToType(MakeHeaderWithInput("FString", ERigVMPinDirection::Input), FAnimNextParamType::GetType<bool>())));
		});
	}

	TEST_METHOD(BindableStructForType_IsTheInverseOfGetBindableValueType)
	{
		TestCommandBuilder.Do(TEXT("Each bindable value type maps back to its bindable, and a type no bindable holds maps to nothing"), [this]()
		{
			const UEnum* Enum = StaticEnum<EAnimNextModuleInitMethod>();
			const TArray<FAnimNextParamType> BindableTypes = {
				FAnimNextParamType::GetType<bool>(),
				FAnimNextParamType::GetType<float>(),
				FAnimNextParamType::GetType<double>(),
				FAnimNextParamType::GetType<int32>(),
				FAnimNextParamType::GetType<int64>(),
				FAnimNextParamType::GetType<uint8>(),
				FAnimNextParamType::GetType<FName>(),
				FAnimNextParamType::GetType<FVector>(),
				FAnimNextParamType::GetType<FQuat>(),
				FAnimNextParamType::GetType<FTransform>(),
				FAnimNextParamType::GetType<FUAFBindableArgumentTestStruct>(),
				FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, Enum),
				FAnimNextParamType(EPropertyBagPropertyType::Object, EPropertyBagContainerType::None, UUAFSystem::StaticClass()),
				FAnimNextParamType::GetType<TArray<double>>(),
			};

			for (const FAnimNextParamType& Type : BindableTypes)
			{
				const TInstancedStruct<FBindableValueBase> Bindable = FBindableValueBase::MakeBindableForType(Type);
				ASSERT_THAT(IsTrue(Bindable.IsValid(), FString::Printf(TEXT("%s has a bindable"), *Type.ToString())));
				ASSERT_THAT(IsTrue(FBindableValueBase::GetBindableValueType(Bindable) == Type, FString::Printf(TEXT("%s round trips"), *Type.ToString())));
			}

			ASSERT_THAT(IsNull(FBindableValueBase::GetBindableStructForType(FAnimNextParamType::GetType<FString>())));
			ASSERT_THAT(IsNull(FBindableValueBase::GetBindableStructForType(FAnimNextParamType(EPropertyBagPropertyType::Class, EPropertyBagContainerType::None, UObject::StaticClass()))));
			ASSERT_THAT(IsNull(FBindableValueBase::GetBindableStructForType(FAnimNextParamType(EPropertyBagPropertyType::Float, EPropertyBagContainerType::Set, nullptr))));
		});
	}

	TEST_METHOD(RegenerateFunctionArguments_MatchesSignature)
	{
		TestCommandBuilder.Do(TEXT("Regenerating gives each input an argument holding its pin default, and a second pass changes nothing"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithMeetsLODFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFPropertyBinding Binding = MakeFunctionBinding("MeetsLOD", Asset);
			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Binding.FunctionCall)));

			const TConstArrayView<FUAFFunctionArgument> Arguments = Binding.FunctionCall.GetArguments();
			ASSERT_THAT(AreEqual(1, Arguments.Num()));
			ASSERT_THAT(IsTrue(Arguments[0].GetName() == "LODThreshold"));
			const FBindableInt32* Value = Arguments[0].GetValue().GetPtr<FBindableInt32>();
			ASSERT_THAT(IsNotNull(Value));
			ASSERT_THAT(AreEqual(3, Value->GetConstantValue()));
			ASSERT_THAT(IsFalse(Value->HasBinding()));

			ASSERT_THAT(IsFalse(FBindingUtils::RegenerateFunctionArguments(Binding.FunctionCall)));
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<bool>(), Asset) == EValidation::Valid));
		});
	}

	TEST_METHOD(RegenerateFunctionArguments_ImportsEachKindOfPinDefault)
	{
		TestCommandBuilder.Do(TEXT("A struct, enum, object and array input each start at their pin default"), [this]()
		{
			{
				UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("FUAFBindableArgumentTestStruct"), TEXT("(Text=\"pin default\",Number=23)"), FUAFBindableArgumentTestStruct::StaticStruct());
				ASSERT_THAT(IsNotNull(Asset));
				FUAFFunctionCall Call = MakeFunctionBinding("Identity", Asset).FunctionCall;
				ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
				const FBindableStruct* Value = Call.GetArguments()[0].GetValue().GetPtr<FBindableStruct>();
				ASSERT_THAT(IsNotNull(Value));
				ASSERT_THAT(IsTrue(Value->GetStructClass() == FUAFBindableArgumentTestStruct::StaticStruct()));
				ASSERT_THAT(AreEqual(FString(TEXT("pin default")), Value->GetConstantValue().Get<FUAFBindableArgumentTestStruct>().Text));
				ASSERT_THAT(AreEqual(23, Value->GetConstantValue().Get<FUAFBindableArgumentTestStruct>().Number));
			}

			{
				const UEnum* Enum = StaticEnum<EAnimNextModuleInitMethod>();
				UUAFSystem* Asset = CreateAssetWithIdentityFunction(RigVMTypeUtils::CPPTypeFromEnum(Enum), TEXT("InitializeAndRun"), Enum);
				ASSERT_THAT(IsNotNull(Asset));
				FUAFFunctionCall Call = MakeFunctionBinding("Identity", Asset).FunctionCall;
				ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
				const FBindableEnum* Value = Call.GetArguments()[0].GetValue().GetPtr<FBindableEnum>();
				ASSERT_THAT(IsNotNull(Value));
				ASSERT_THAT(IsTrue(Value->GetEnumClass() == Enum));
				ASSERT_THAT(IsTrue(Value->GetConstantValue<EAnimNextModuleInitMethod>() == EAnimNextModuleInitMethod::InitializeAndRun));
			}

			{
				UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("TObjectPtr<UUAFSystem>"), FString(), UUAFSystem::StaticClass());
				ASSERT_THAT(IsNotNull(Asset));
				FUAFFunctionCall Call = MakeFunctionBinding("Identity", Asset).FunctionCall;
				ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
				const FBindableObject* Value = Call.GetArguments()[0].GetValue().GetPtr<FBindableObject>();
				ASSERT_THAT(IsNotNull(Value));
				ASSERT_THAT(IsTrue(Value->GetObjectClass() == UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNull(Value->GetConstantValue()));
			}

			{
				UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("TArray<double>"), TEXT("(1.000000,2.000000)"));
				ASSERT_THAT(IsNotNull(Asset));
				FUAFFunctionCall Call = MakeFunctionBinding("Identity", Asset).FunctionCall;
				ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
				const FBindableContainer* Value = Call.GetArguments()[0].GetValue().GetPtr<FBindableContainer>();
				ASSERT_THAT(IsNotNull(Value));
				const TArray<double>* Constant = Value->GetConstantValuePtr<TArray<double>>();
				ASSERT_THAT(IsNotNull(Constant));
				ASSERT_THAT(IsTrue(*Constant == TArray<double>{ 1.0, 2.0 }));
				ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Call, Asset) == EValidation::Valid));
			}
		});
	}

	TEST_METHOD(MissingArguments_FailValidation)
	{
		TestCommandBuilder.Do(TEXT("A binding to a function with inputs fails validation until it has an argument for each input"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithMeetsLODFunction();
			ASSERT_THAT(IsNotNull(Asset));

			const FRigVMGraphFunctionHeader Header = ResolveHeaderByName("MeetsLOD", Asset);
			ASSERT_THAT(IsTrue(Header.IsValid()));
			ASSERT_THAT(IsFalse(FValidation::AreFunctionArgumentsValid(Header, {})));

			FUAFPropertyBinding Binding = MakeFunctionBinding("MeetsLOD", Asset);
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<bool>(), Asset) == EValidation::FunctionArgumentsInvalid));

			FBindingUtils::RegenerateFunctionArguments(Binding.FunctionCall);
			ASSERT_THAT(IsTrue(FValidation::AreFunctionArgumentsValid(Header, Binding.FunctionCall.GetArguments())));
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<bool>(), Asset) == EValidation::Valid));
		});
	}

	TEST_METHOD(DuplicateExtraOrMistypedArguments_FailValidation)
	{
		TestCommandBuilder.Do(TEXT("Each input needs exactly one argument of its own type, and no argument may name anything else"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));
			const FRigVMGraphFunctionHeader Header = ResolveHeaderByName("GetInput", Asset);
			ASSERT_THAT(IsTrue(Header.IsValid()));

			// Arguments match their inputs by name, so their order doesn't matter
			const TArray<FUAFFunctionArgument> Arguments = { MakeArgument("Second", FBindableInt32(11)), MakeArgument("First", FBindableInt32(7)) };
			ASSERT_THAT(IsTrue(FValidation::AreFunctionArgumentsValid(Header, Arguments)));

			const TArray<FUAFFunctionArgument> Duplicate = { MakeArgument("First", FBindableInt32(7)), MakeArgument("First", FBindableInt32(11)) };
			ASSERT_THAT(IsFalse(FValidation::AreFunctionArgumentsValid(Header, Duplicate)));

			TArray<FUAFFunctionArgument> Extra = Arguments;
			Extra.Add(MakeArgument("Third", FBindableInt32(13)));
			ASSERT_THAT(IsFalse(FValidation::AreFunctionArgumentsValid(Header, Extra)));

			// The runtime would convert a float to int32, but a mistyped argument is stale data that regeneration should replace
			const TArray<FUAFFunctionArgument> Mistyped = { MakeArgument("First", FBindableFloat(7.0f)), MakeArgument("Second", FBindableInt32(11)) };
			ASSERT_THAT(IsFalse(FValidation::AreFunctionArgumentsValid(Header, Mistyped)));

			const TArray<FUAFFunctionArgument> Empty = { FUAFFunctionArgument("First", TInstancedStruct<FBindableValueBase>()), MakeArgument("Second", FBindableInt32(11)) };
			ASSERT_THAT(IsFalse(FValidation::AreFunctionArgumentsValid(Header, Empty)));
		});
	}

	TEST_METHOD(ReorderedInputs_MatchByName)
	{
		TestCommandBuilder.Do(TEXT("Reordering inputs keeps the arguments valid, and regenerating moves them into the new order with their values"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));
			URigVMLibraryNode* FunctionNode = ResolveHeaderByName("GetInput", Asset).LibraryPointer.ResolveLibraryNode<URigVMLibraryNode>(true);
			ASSERT_THAT(IsNotNull(FunctionNode));
			URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
			ASSERT_THAT(IsNotNull(Controller));

			FBindableInt32 Nested(11);
			Nested.SetBinding(MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(0)), MakeArgument("Second", FBindableInt32(23)) }));
			FUAFPropertyBinding Binding = MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(7)), MakeArgument("Second", Nested) });

			ASSERT_THAT(IsTrue(Controller->SetExposedPinIndex("Second", FunctionNode->FindPin(TEXT("First"))->GetPinIndex())));
			UUAFRigVMAssetLibrary::RecompileVM(Asset);
			ASSERT_THAT(IsTrue(FValidation::AreFunctionArgumentsValid(ResolveHeaderByName("GetInput", Asset), Binding.FunctionCall.GetArguments())));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);
			FBindableInt32 Field(-1);
			Field.SetBinding(Binding);
			ASSERT_THAT(AreEqual(23, Field.GetValue(&Instance)));

			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Binding.FunctionCall)));
			const TConstArrayView<FUAFFunctionArgument> Arguments = Binding.FunctionCall.GetArguments();
			ASSERT_THAT(IsTrue(Arguments[0].GetName() == "Second"));
			ASSERT_THAT(AreEqual(11, Arguments[0].GetValue().Get<FBindableInt32>().GetConstantValue()));
			ASSERT_THAT(IsNotNull(Arguments[0].GetValue().Get<FBindableInt32>().GetBinding()));
			ASSERT_THAT(IsTrue(Arguments[1].GetName() == "First"));
			ASSERT_THAT(AreEqual(7, Arguments[1].GetValue().Get<FBindableInt32>().GetConstantValue()));

			Field.SetBinding(MoveTemp(Binding));
			ASSERT_THAT(AreEqual(23, Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(RenamedInput_KeepsValueByPosition)
	{
		TestCommandBuilder.Do(TEXT("A renamed input fails validation until its arguments are regenerated, which keeps its value"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));
			URigVMLibraryNode* FunctionNode = ResolveHeaderByName("GetInput", Asset).LibraryPointer.ResolveLibraryNode<URigVMLibraryNode>(true);
			ASSERT_THAT(IsNotNull(FunctionNode));
			URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
			ASSERT_THAT(IsNotNull(Controller));

			FUAFPropertyBinding Binding = MakeFunctionBinding("GetInput", Asset, { MakeArgument("First", FBindableInt32(7)), MakeArgument("Second", FBindableInt32(11)) });

			ASSERT_THAT(IsTrue(Controller->RenameExposedPin("Second", "Renamed")));
			UUAFRigVMAssetLibrary::RecompileVM(Asset);
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<int32>(), Asset) == EValidation::FunctionArgumentsInvalid));

			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Binding.FunctionCall)));
			const TConstArrayView<FUAFFunctionArgument> Arguments = Binding.FunctionCall.GetArguments();
			ASSERT_THAT(IsTrue(Arguments[0].GetName() == "First"));
			ASSERT_THAT(AreEqual(7, Arguments[0].GetValue().Get<FBindableInt32>().GetConstantValue()));
			ASSERT_THAT(IsTrue(Arguments[1].GetName() == "Renamed"));
			ASSERT_THAT(AreEqual(11, Arguments[1].GetValue().Get<FBindableInt32>().GetConstantValue()));
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<int32>(), Asset) == EValidation::Valid));

			FUAFAssetInstance Instance;
			FFixture::InitInstanceFromAsset(Instance, Asset);
			FBindableInt32 Field(-1);
			Field.SetBinding(MoveTemp(Binding));
			ASSERT_THAT(AreEqual(11, Field.GetValue(&Instance)));
		});
	}

	TEST_METHOD(RegenerateFunctionArguments_MatchesNameBeforePosition)
	{
		TestCommandBuilder.Do(TEXT("A position is only reused when no input has that argument's name, and never for the wrong type"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithTwoInputFunction();
			ASSERT_THAT(IsNotNull(Asset));

			// Second still names an input, so First does not take it from position 0 and gets its pin default
			FUAFFunctionCall Call = MakeFunctionBinding("GetInput", Asset, { MakeArgument("Second", FBindableInt32(11)), MakeArgument("Removed", FBindableInt32(13)) }).FunctionCall;
			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
			ASSERT_THAT(AreEqual(2, Call.GetArguments().Num()));
			ASSERT_THAT(IsTrue(Call.GetArguments()[0].GetName() == "First"));
			ASSERT_THAT(AreEqual(3, Call.GetArguments()[0].GetValue().Get<FBindableInt32>().GetConstantValue()));
			ASSERT_THAT(IsTrue(Call.GetArguments()[1].GetName() == "Second"));
			ASSERT_THAT(AreEqual(11, Call.GetArguments()[1].GetValue().Get<FBindableInt32>().GetConstantValue()));

			FUAFFunctionCall WrongType = MakeFunctionBinding("GetInput", Asset, { MakeArgument("Old", FBindableFloat(17.0f)), MakeArgument("Second", FBindableFloat(19.0f)) }).FunctionCall;
			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(WrongType)));
			ASSERT_THAT(AreEqual(3, WrongType.GetArguments()[0].GetValue().Get<FBindableInt32>().GetConstantValue()));
			ASSERT_THAT(AreEqual(5, WrongType.GetArguments()[1].GetValue().Get<FBindableInt32>().GetConstantValue()));
		});
	}

	TEST_METHOD(ChangedInputType_FailsValidationUntilRegenerated)
	{
		TestCommandBuilder.Do(TEXT("Changing an input's type invalidates its argument, and regenerating replaces it with one of the new type"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("int32"), TEXT("0"));
			ASSERT_THAT(IsNotNull(Asset));
			URigVMLibraryNode* FunctionNode = ResolveHeaderByName("Identity", Asset).LibraryPointer.ResolveLibraryNode<URigVMLibraryNode>(true);
			ASSERT_THAT(IsNotNull(FunctionNode));
			URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(Asset, FunctionNode->GetContainedGraph());
			ASSERT_THAT(IsNotNull(Controller));

			FUAFFunctionCall Call = MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", FBindableInt32(7)) }).FunctionCall;
			ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Call, Asset) == EValidation::Valid));

			// The int32 return value can't stay linked to a float input
			ASSERT_THAT(IsTrue(Controller->BreakAllLinks(FunctionNode->GetEntryNode()->FindPin(TEXT("Input"))->GetPinPath(), /*bAsInput*/ false)));
			bool bSetupUndoRedo = false;
			ASSERT_THAT(IsTrue(Controller->ChangeExposedPinType("Input", TEXT("float"), NAME_None, bSetupUndoRedo)));
			UUAFRigVMAssetLibrary::RecompileVM(Asset);
			ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Call, Asset) == EValidation::FunctionArgumentsInvalid));

			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
			ASSERT_THAT(IsNotNull(Call.GetArguments()[0].GetValue().GetPtr<FBindableFloat>()));
			ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Call, Asset) == EValidation::Valid));
		});
	}

	TEST_METHOD(AddedInput_FailsValidationOfAnExistingBinding)
	{
		TestCommandBuilder.Do(TEXT("Adding an input to a bound function makes its binding fail validation until it is regenerated"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetBool"), TEXT("bool"), TEXT("true"));
			ASSERT_THAT(IsNotNull(Asset));
			FUAFPropertyBinding Binding = MakeFunctionBinding("GetBool", Asset);
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<bool>(), Asset) == EValidation::Valid));

			URigVMLibraryNode* FunctionNode = ResolveHeaderByName("GetBool", Asset).LibraryPointer.ResolveLibraryNode<URigVMLibraryNode>(true);
			ASSERT_THAT(IsNotNull(FunctionNode));
			UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input, TEXT("NewInput"), TEXT("int32"), NAME_None, TEXT("3"));
			UUAFRigVMAssetLibrary::RecompileVM(Asset);
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<bool>(), Asset) == EValidation::FunctionArgumentsInvalid));

			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Binding.FunctionCall)));
			ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<bool>(), Asset) == EValidation::Valid));
		});
	}

	TEST_METHOD(NestingPastLimit_FailsValidation)
	{
		TestCommandBuilder.Do(TEXT("Nesting function calls up to the runtime limit validates, and one more call fails"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithIdentityFunction(TEXT("int32"), TEXT("0"));
			ASSERT_THAT(IsNotNull(Asset));

			FBindableInt32 Value(17);
			for (int32 Depth = 1; Depth <= FUAFFunctionCall::MaxCallDepth + 1; ++Depth)
			{
				const FUAFPropertyBinding Binding = MakeFunctionBinding("Identity", Asset, { MakeArgument("Input", Value) });
				const EValidation Expected = Depth <= FUAFFunctionCall::MaxCallDepth ? EValidation::Valid : EValidation::FunctionNestingTooDeep;
				ASSERT_THAT(IsTrue(FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<int32>(), Asset) == Expected, FString::Printf(TEXT("Binding at depth %d"), Depth)));
				ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Binding.FunctionCall, Asset) == Expected, FString::Printf(TEXT("Call at depth %d"), Depth)));

				FBindableInt32 Outer(-Depth);
				Outer.SetBinding(Binding);
				Value = MoveTemp(Outer);
			}
		});
	}

	TEST_METHOD(FunctionCall_ValidatesArgumentsOutsideABinding)
	{
		TestCommandBuilder.Do(TEXT("A call outside a binding needs arguments that match the function's inputs, and a call with no function has none"), [this]()
		{
			UUAFSystem* Asset = CreateAssetWithMeetsLODFunction();
			ASSERT_THAT(IsNotNull(Asset));

			FUAFFunctionCall Call = MakeFunctionBinding("MeetsLOD", Asset).FunctionCall;
			ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Call, Asset) == EValidation::FunctionArgumentsInvalid));
			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(Call)));
			ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(Call, Asset) == EValidation::Valid));

			UUAFSystem* StringAsset = CreateAssetWithIdentityFunction(TEXT("FString"), FString());
			ASSERT_THAT(IsNotNull(StringAsset));
			const FUAFFunctionCall StringCall = MakeFunctionBinding("Identity", StringAsset).FunctionCall;
			ASSERT_THAT(IsTrue(FValidation::ValidateFunctionCall(StringCall, StringAsset) == EValidation::FunctionIncompatible));

			FUAFFunctionCall NoFunction(FAnimNextFunctionReference(), { MakeArgument("LODThreshold", FBindableInt32(7)) });
			ASSERT_THAT(IsTrue(FBindingUtils::RegenerateFunctionArguments(NoFunction)));
			ASSERT_THAT(IsTrue(NoFunction.GetArguments().IsEmpty()));
			ASSERT_THAT(IsFalse(FBindingUtils::RegenerateFunctionArguments(NoFunction)));
		});
	}

	TEST_METHOD(RegenerateFunctionArguments_KeepsArgumentsOfAMissingFunction)
	{
		TestCommandBuilder.Do(TEXT("A call whose function can't be found keeps its arguments, so a function that is only missing for now loses nothing"), [this]()
		{
			FUAFFunctionCall Call(MakeUncalledFunctionReference(), { MakeArgument("Input", FBindableInt32(7)) });
			TestRunner->AddExpectedMessagePlain(TEXT("so its arguments are left as they are"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ASSERT_THAT(IsFalse(FBindingUtils::RegenerateFunctionArguments(Call)));
			ASSERT_THAT(AreEqual(1, Call.GetArguments().Num()));
			ASSERT_THAT(AreEqual(7, Call.GetArguments()[0].GetValue().Get<FBindableInt32>().GetConstantValue()));
		});
	}

	TEST_METHOD(NestedArgumentPaths_ResolveToTheirBindables)
	{
		TestCommandBuilder.Do(TEXT("Every bindable inside nested arguments is visited, and its path resolves back to it"), [this]()
		{
			FBindableInt32 Leaf(7);
			Leaf.SetBinding(FUAFPropertyBinding());
			FBindableInt32 Middle;
			Middle.SetBinding(MakeFunctionBinding(FAnimNextFunctionReference(), { MakeArgument("Leaf", Leaf) }));
			FInstancedStruct Root = FInstancedStruct::Make<FBindableBool>();
			Root.GetMutable<FBindableBool>().SetBinding(MakeFunctionBinding(FAnimNextFunctionReference(), { MakeArgument("Middle", Middle), MakeArgument("Leaf", Leaf) }));

			// The root, the middle argument and both leaves
			int32 NumBindables = 0;
			FBindingUtils::Visit(Root, FBindableValueBase::StaticStruct(),
				[this, &Root, &NumBindables](const void* InBindable, const UE::UAF::UncookedOnly::FUAFBindingSite& InSite)
				{
					++NumBindables;

					// The walk starts at Root, which has no path to resolve.
					if (InSite.PropertyPath.IsEmpty())
					{
						ASSERT_THAT(IsTrue(InBindable == Root.GetMemory()));
						return;
					}

					const FBindableValueBase* Resolved = FBindingUtils::ResolvePathToBindable(Root.GetMutableMemory(), Root.GetScriptStruct(), InSite.PropertyPath);
					ASSERT_THAT(IsTrue(Resolved == InBindable, InSite.PropertyPath));
					ASSERT_THAT(IsTrue(Resolved == InSite.GetOwningBindable(), InSite.PropertyPath));
				});
			ASSERT_THAT(AreEqual(4, NumBindables));

			FBindableValueBase* ResolvedLeaf = FBindingUtils::ResolvePathToBindable(Root.GetMutableMemory(), Root.GetScriptStruct(),
				TEXT("Binding.FunctionCall.Arguments[0].Value.Binding.FunctionCall.Arguments[0].Value"));
			ASSERT_THAT(IsNotNull(ResolvedLeaf));
			ResolvedLeaf->ClearBinding();

			const FBindableInt32& StoredMiddle = Root.Get<FBindableBool>().GetBinding()->FunctionCall.GetArguments()[0].GetValue().Get<FBindableInt32>();
			const FBindableInt32& StoredLeaf = StoredMiddle.GetBinding()->FunctionCall.GetArguments()[0].GetValue().Get<FBindableInt32>();
			ASSERT_THAT(IsFalse(StoredLeaf.HasBinding()));

			ASSERT_THAT(IsNull(FBindingUtils::ResolvePathToBindable(Root.GetMutableMemory(), Root.GetScriptStruct(), TEXT("Binding.FunctionCall.Arguments[99].Value"))));
			ASSERT_THAT(IsNull(FBindingUtils::ResolvePathToBindable(Root.GetMutableMemory(), Root.GetScriptStruct(), TEXT("Binding.FunctionCall.Arguments[-1].Value"))));
		});
	}

	TEST_METHOD(DetailsPanel_EditsNestedArgumentsOnEveryObjectWithUndo)
	{
		TestCommandBuilder.Do(TEXT("The details panel edits a nested argument on several objects at once, and the edit undoes and redoes"), [this]()
		{
			TStrongObjectPtr<UUAFSystem> Asset(CreateAssetWithIdentityFunction(TEXT("int32"), TEXT("0")));
			ASSERT_THAT(IsNotNull(Asset.Get()));
			TStrongObjectPtr<UUAFBindableFunctionTestObject> First(NewObject<UUAFBindableFunctionTestObject>(Asset.Get(), NAME_None, RF_Transactional));
			TStrongObjectPtr<UUAFBindableFunctionTestObject> Second(NewObject<UUAFBindableFunctionTestObject>(Asset.Get(), NAME_None, RF_Transactional));
			const TArray<UObject*> Objects = { First.Get(), Second.Get() };

			// Identity(Identity(7)) on both objects.
			// Inside an instanced struct the property editor only lists an array's elements when the array is the same in every selected object.
			// So the arguments match, and only each object's own constant differs.
			FBindableInt32 Middle(17);
			Middle.SetBinding(MakeFunctionBinding("Identity", Asset.Get(), { MakeArgument("Input", FBindableInt32(7)) }));
			const FUAFPropertyBinding Binding = MakeFunctionBinding("Identity", Asset.Get(), { MakeArgument("Input", Middle) });
			First->Value.SetConstantValue(100);
			First->Value.SetBinding(Binding);
			Second->Value.SetConstantValue(200);
			Second->Value.SetBinding(Binding);

			FPropertyEditorModule& PropertyEditor = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
			const TSharedRef<IPropertyRowGenerator> Generator = PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
			Generator->SetObjects(Objects);
			TSharedPtr<IPropertyHandle> Handle = FindTestValueHandle(Generator->GetRootTreeNodes());
			ASSERT_THAT(IsNotNull(Handle.Get()));

			// Value.Binding.FunctionCall.Arguments[0].Value, twice
			for (int32 Depth = 0; Depth < 2; ++Depth)
			{
				const TSharedPtr<IPropertyHandle> FunctionCall = Handle->GetChildHandle("FunctionCall");
				ASSERT_THAT(IsNotNull(FunctionCall.Get()));
				const TSharedPtr<IPropertyHandle> Arguments = FunctionCall->GetChildHandle("Arguments");
				ASSERT_THAT(IsNotNull(Arguments.Get()));
				const TSharedPtr<IPropertyHandle> Argument = Arguments->GetChildHandle(0);
				ASSERT_THAT(IsNotNull(Argument.Get()));
				Handle = Argument->GetChildHandle("Value");
				ASSERT_THAT(IsNotNull(Handle.Get()));
			}

			const TSharedPtr<IPropertyHandle> Constant = Handle->GetChildHandle("ConstantValue");
			ASSERT_THAT(IsNotNull(Constant.Get()));
			int32 LeafValue = 0;
			ASSERT_THAT(IsTrue(Constant->GetValue(LeafValue) == FPropertyAccess::Success));
			ASSERT_THAT(AreEqual(7, LeafValue));
			ASSERT_THAT(IsTrue(Constant->SetValue(55) == FPropertyAccess::Success));

			auto GetMiddle = [](const UUAFBindableFunctionTestObject& InObject) -> const FBindableInt32&
			{
				return InObject.Value.GetBinding()->FunctionCall.GetArguments()[0].GetValue().Get<FBindableInt32>();
			};
			auto GetLeafValue = [&GetMiddle](const UUAFBindableFunctionTestObject& InObject)
			{
				return GetMiddle(InObject).GetBinding()->FunctionCall.GetArguments()[0].GetValue().Get<FBindableInt32>().GetConstantValue();
			};

			ASSERT_THAT(AreEqual(55, GetLeafValue(*First)));
			ASSERT_THAT(AreEqual(55, GetLeafValue(*Second)));
			ASSERT_THAT(AreEqual(17, GetMiddle(*First).GetConstantValue()));
			ASSERT_THAT(AreEqual(17, GetMiddle(*Second).GetConstantValue()));
			ASSERT_THAT(AreEqual(100, First->Value.GetConstantValue()));
			ASSERT_THAT(AreEqual(200, Second->Value.GetConstantValue()));

			ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
			ASSERT_THAT(AreEqual(7, GetLeafValue(*First)));
			ASSERT_THAT(AreEqual(7, GetLeafValue(*Second)));
			ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
			ASSERT_THAT(AreEqual(55, GetLeafValue(*First)));
			ASSERT_THAT(AreEqual(55, GetLeafValue(*Second)));
			ASSERT_THAT(AreEqual(100, First->Value.GetConstantValue()));
			ASSERT_THAT(AreEqual(200, Second->Value.GetConstantValue()));

			// Rebuilding after undo and redo must not trip over the replaced argument memory
			Generator->SetObjects(Objects);
			ASSERT_THAT(IsNotNull(FindTestValueHandle(Generator->GetRootTreeNodes()).Get()));
		});
	}

	TEST_METHOD(DetailsPanel_WritesEachObjectsArgumentAsText)
	{
		TestCommandBuilder.Do(TEXT("An argument's bindable written as text gives each object its own value and clears its binding, and the write undoes and redoes"), [this]()
		{
			TStrongObjectPtr<UUAFSystem> Asset(CreateAssetWithIdentityFunction(TEXT("int32"), TEXT("0")));
			ASSERT_THAT(IsNotNull(Asset.Get()));
			TStrongObjectPtr<UUAFBindableFunctionTestObject> First(NewObject<UUAFBindableFunctionTestObject>(Asset.Get(), NAME_None, RF_Transactional));
			TStrongObjectPtr<UUAFBindableFunctionTestObject> Second(NewObject<UUAFBindableFunctionTestObject>(Asset.Get(), NAME_None, RF_Transactional));
			const TArray<UObject*> Objects = { First.Get(), Second.Get() };

			// Identity(Identity(7)) on both objects, so the property editor lists the argument.
			FBindableInt32 Middle(17);
			Middle.SetBinding(MakeFunctionBinding("Identity", Asset.Get(), { MakeArgument("Input", FBindableInt32(7)) }));
			const FUAFPropertyBinding Binding = MakeFunctionBinding("Identity", Asset.Get(), { MakeArgument("Input", Middle) });
			First->Value.SetConstantValue(100);
			First->Value.SetBinding(Binding);
			Second->Value.SetConstantValue(200);
			Second->Value.SetBinding(Binding);

			FPropertyEditorModule& PropertyEditor = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
			const TSharedRef<IPropertyRowGenerator> Generator = PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
			Generator->SetObjects(Objects);
			const TSharedPtr<IPropertyHandle> Handle = FindTestValueHandle(Generator->GetRootTreeNodes());
			ASSERT_THAT(IsNotNull(Handle.Get()));

			// Value.Binding.FunctionCall.Arguments[0].Value, the TInstancedStruct holding Middle
			const TSharedPtr<IPropertyHandle> FunctionCall = Handle->GetChildHandle("FunctionCall");
			ASSERT_THAT(IsNotNull(FunctionCall.Get()));
			const TSharedPtr<IPropertyHandle> Arguments = FunctionCall->GetChildHandle("Arguments");
			ASSERT_THAT(IsNotNull(Arguments.Get()));
			const TSharedPtr<IPropertyHandle> Argument = Arguments->GetChildHandle(0);
			ASSERT_THAT(IsNotNull(Argument.Get()));
			const TSharedPtr<IPropertyHandle> ArgumentValue = Argument->GetChildHandle("Value");
			ASSERT_THAT(IsNotNull(ArgumentValue.Get()));

			const UE::UAF::Editor::FBindablePropertyHandle BindableHandle(ArgumentValue);
			ASSERT_THAT(IsTrue(BindableHandle.IsInstancedStructBindable()));

			// What Clear Binding writes on an argument row, with a different constant for each object.
			const FBindableInt32 FirstMiddle(1);
			const FBindableInt32 SecondMiddle(2);
			const TArray<FString> PerObjectValues =
			{
				BindableHandle.ExportText(FBindableInt32::StaticStruct(), reinterpret_cast<const uint8*>(&FirstMiddle)),
				BindableHandle.ExportText(FBindableInt32::StaticStruct(), reinterpret_cast<const uint8*>(&SecondMiddle))
			};
			ASSERT_THAT(IsTrue(ArgumentValue->SetPerObjectValues(PerObjectValues) == FPropertyAccess::Success));

			auto GetMiddle = [](const UUAFBindableFunctionTestObject& InObject) -> const FBindableInt32&
			{
				return InObject.Value.GetBinding()->FunctionCall.GetArguments()[0].GetValue().Get<FBindableInt32>();
			};

			ASSERT_THAT(IsFalse(GetMiddle(*First).HasBinding()));
			ASSERT_THAT(IsFalse(GetMiddle(*Second).HasBinding()));
			ASSERT_THAT(AreEqual(1, GetMiddle(*First).GetConstantValue()));
			ASSERT_THAT(AreEqual(2, GetMiddle(*Second).GetConstantValue()));
			ASSERT_THAT(AreEqual(100, First->Value.GetConstantValue()));
			ASSERT_THAT(AreEqual(200, Second->Value.GetConstantValue()));

			ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
			ASSERT_THAT(IsTrue(GetMiddle(*First).HasBinding()));
			ASSERT_THAT(IsTrue(GetMiddle(*Second).HasBinding()));
			ASSERT_THAT(AreEqual(17, GetMiddle(*First).GetConstantValue()));
			ASSERT_THAT(AreEqual(17, GetMiddle(*Second).GetConstantValue()));

			ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
			ASSERT_THAT(IsFalse(GetMiddle(*First).HasBinding()));
			ASSERT_THAT(IsFalse(GetMiddle(*Second).HasBinding()));
			ASSERT_THAT(AreEqual(1, GetMiddle(*First).GetConstantValue()));
			ASSERT_THAT(AreEqual(2, GetMiddle(*Second).GetConstantValue()));
		});
	}
};

// Sub-property bindings whose leaf is a bitfield bool. A copy that applies the leaf's bit mask to the
// native bool target stores the mask itself (e.g. 0x04), which is not a valid bool value.
// Sub-property bindings from integer members narrower than the target convert by value, so signed values
// sign-extend instead of being byte-copied into the low bytes.
TEST_CLASS(FBindableIntSubPropertyTests, "Animation.UAF.Functional")
{
	TEST_METHOD(FBindableInt32_NarrowSignedLeaf_SignExtends)
	{
		TestCommandBuilder
			.Do(TEXT("int8/int16 members resolve with their sign; uint8 members stay unsigned"), [&]()
			{
				const FName VariableName(TEXT("NarrowInts"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<FUAFNarrowIntTestStruct>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FUAFNarrowIntTestStruct Source;
				Source.SignedByte = -1;
				Source.SignedShort = -300;
				Source.UnsignedByte = 255;
				ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), Source) == EPropertyBagResult::Success));

				auto Resolve = [&Instance, &VariableName, Asset](const TCHAR* Member)
				{
					FBindableInt32 Field;
					Field.SetConstantValue(12345);
					Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, Member));
					return Field.GetValue(&Instance);
				};
				ASSERT_THAT(AreEqual(-1, Resolve(TEXT("SignedByte"))));
				ASSERT_THAT(AreEqual(-300, Resolve(TEXT("SignedShort"))));
				ASSERT_THAT(AreEqual(255, Resolve(TEXT("UnsignedByte"))));
			});
	}
};

// Every conversion gives the same result whether the value comes from a variable, a struct member (sub-property) or a
// function return. Constants are sentinels, so a source that falls back instead of converting fails.
TEST_CLASS(FBindableConversionConsistencyTests, "Animation.UAF.Functional")
{
	// Reports which binding source broke an expectation
	void Expect(bool bCondition, const TCHAR* InSourceName, const TCHAR* InExpectation)
	{
		if (!bCondition)
		{
			TestRunner->AddError(FString::Printf(TEXT("%s (%s binding)"), InExpectation, InSourceName));
		}
	}

	TEST_METHOD(Int32ToFloat_ConvertsByValue)
	{
		TestCommandBuilder
			.Do(TEXT("int32 into FBindableFloat"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Int32 = 7;
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Int32, TEXT("Int32"), TEXT("int32"), TEXT("7"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableFloat Field(-1.f);
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance) == 7.f, SourceName, TEXT("int32 7 reads as 7.0f"));
					});
			});
	}

	TEST_METHOD(FloatToInt32_TruncatesTowardZero)
	{
		TestCommandBuilder
			.Do(TEXT("float into FBindableInt32"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Float = -2.75f;
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Float, TEXT("Float"), TEXT("float"), TEXT("-2.750000"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableInt32 Field(12345);
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance) == -2, SourceName, TEXT("float -2.75 reads as -2"));
					});
			});
	}

	TEST_METHOD(DoubleToFloat_ConvertsByValue)
	{
		TestCommandBuilder
			.Do(TEXT("double into FBindableFloat"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Double = 1.5;
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Double, TEXT("Double"), TEXT("double"), TEXT("1.500000"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableFloat Field(-1.f);
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance) == 1.5f, SourceName, TEXT("double 1.5 reads as 1.5f"));
					});
			});
	}

	TEST_METHOD(Int64ToInt32_Truncates)
	{
		TestCommandBuilder
			.Do(TEXT("int64 into FBindableInt32"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Int64 = (int64(1) << 33) + 5;
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Int64, TEXT("Int64"), TEXT("int64"), TEXT("8589934597"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableInt32 Field(12345);
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance) == 5, SourceName, TEXT("int64 2^33 + 5 reads as its low 32 bits, 5"));
					});
			});
	}

	TEST_METHOD(BoolToInt32_ConvertsToOne)
	{
		TestCommandBuilder
			.Do(TEXT("bool into FBindableInt32"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Bool = true;
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Bool, TEXT("Bool"), TEXT("bool"), TEXT("True"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableInt32 Field(12345);
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance) == 1, SourceName, TEXT("true reads as 1"));
					});
			});
	}

	TEST_METHOD(Int32ToBool_NonZeroIsTrue)
	{
		TestCommandBuilder
			.Do(TEXT("int32 into FBindableBool"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Int32 = 2;
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Int32, TEXT("Int32"), TEXT("int32"), TEXT("2"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableBool Field(false);
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance), SourceName, TEXT("int32 2 reads as true"));
					});
			});
	}

	TEST_METHOD(FloatArrayToDoubleContainer_ConvertsElements)
	{
		TestCommandBuilder
			.Do(TEXT("TArray<float> into a TArray<double> container"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Floats = { 1.f, 2.f };
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Floats, TEXT("Floats"), TEXT("TArray<float>"), TEXT("(1.000000,2.000000)"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableContainer Field = FBindableContainer::Make<TArray<double>>();
						Field.SetConstantValue(TArray<double>{ 99.0 });
						Field.SetBinding(Binding);
						Expect(Field.GetValue<TArray<double>>(&Instance) == TArray<double>{ 1.0, 2.0 }, SourceName, TEXT("floats read as doubles"));
					});
			});
	}

	TEST_METHOD(DoubleArrayToFloatContainer_ConvertsElements)
	{
		TestCommandBuilder
			.Do(TEXT("TArray<double> into a TArray<float> container"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Doubles = { 1.0, 2.0 };
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Doubles, TEXT("Doubles"), TEXT("TArray<double>"), TEXT("(1.000000,2.000000)"), nullptr,
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableContainer Field = FBindableContainer::Make<TArray<float>>();
						Field.SetConstantValue(TArray<float>{ 99.f });
						Field.SetBinding(Binding);
						Expect(Field.GetValue<TArray<float>>(&Instance) == TArray<float>{ 1.f, 2.f }, SourceName, TEXT("doubles read as floats"));
					});
			});
	}

	TEST_METHOD(SubclassObject_Upcasts)
	{
		TestCommandBuilder
			.Do(TEXT("a UUAFSystem into FBindableObject (a UObject)"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.System = GetMutableDefault<UUAFSystem>();
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::System, TEXT("System"), TEXT("TObjectPtr<UUAFSystem>"),
					TEXT("/Script/UAF.Default__UAFSystem"), TEXT("/Script/UAF.UAFSystem"),
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableObject Field(nullptr, UUAFSharedVariables::StaticClass());
						Field.SetBinding(Binding);
						Expect(Field.GetValue(&Instance) == GetMutableDefault<UUAFSystem>(), SourceName, TEXT("the subclass object reads as itself"));
					});
			});
	}

	TEST_METHOD(SubclassObjectArray_Upcasts)
	{
		TestCommandBuilder
			.Do(TEXT("TArray<UUAFSystem*> into a TArray<UObject*> container"), [&]()
			{
				FUAFConversionSourceStruct Source;
				Source.Systems = { GetMutableDefault<UUAFSystem>() };
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Systems, TEXT("Systems"), TEXT("TArray<TObjectPtr<UUAFSystem>>"),
					TEXT("(/Script/UAF.Default__UAFSystem)"), TEXT("/Script/UAF.UAFSystem"),
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FBindableContainer Field = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
						Field.SetBinding(Binding);
						const TArray<TObjectPtr<UObject>> Expected = { GetMutableDefault<UUAFSystem>() };
						Expect(Field.GetValue<TArray<TObjectPtr<UObject>>>(&Instance) == Expected, SourceName, TEXT("the elements read as UObjects"));
					});
			});
	}

	TEST_METHOD(BaseClassObjectArray_DowncastIsRefused)
	{
		TestCommandBuilder
			.Do(TEXT("TArray<UObject*> into a TArray<UUAFSystem*> container falls back to the constant"), [&]()
			{
				// A class object, which is not a UUAFSystem
				FUAFConversionSourceStruct Source;
				Source.Objects = { UPackage::StaticClass() };
				// The function source reports its refused copy-out
				TestRunner->AddExpectedError(TEXT("single-output copy-out failed for 'GetSource'"), EAutomationExpectedErrorFlags::Contains, 1);
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::Objects, TEXT("Objects"), TEXT("TArray<TObjectPtr<UObject>>"),
					TEXT("(/Script/CoreUObject.Package)"), TEXT("/Script/CoreUObject.Object"),
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						const TArray<TObjectPtr<UUAFSystem>> Constant = { GetMutableDefault<UUAFSystem>() };
						FBindableContainer Field = FBindableContainer::Make<TArray<TObjectPtr<UUAFSystem>>>();
						Field.SetConstantValue(Constant);
						Field.SetBinding(Binding);
						Expect(Field.GetValue<TArray<TObjectPtr<UUAFSystem>>>(&Instance) == Constant, SourceName, TEXT("the downcast is refused and the constant used"));
					});
			});
	}

	TEST_METHOD(DerivedStruct_ReadsAsBase)
	{
		TestCommandBuilder
			.Do(TEXT("a struct derived from FBindableStruct's struct into FBindableStruct"), [this]()
			{
				FUAFConversionSourceStruct Source;
				Source.DerivedStruct.Floats = { 1.f, 2.f };
				Source.DerivedStruct.ExtraFloats = { 3.f };
				const UScriptStruct* ReturnStruct = FUAFDerivedArrayBindingSourceStruct::StaticStruct();
				ForEachBindingSource(*TestRunner, Source, &FUAFConversionSourceStruct::DerivedStruct, TEXT("DerivedStruct"), *ReturnStruct->GetStructCPPName(),
					TEXT("(Floats=(1.000000,2.000000),ExtraFloats=(3.000000))"), *ReturnStruct->GetPathName(),
					[this](const TCHAR* SourceName, const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance)
					{
						FUAFArrayBindingSourceStruct Constant;
						Constant.Floats = { 99.f };
						FBindableStruct Field(Constant);
						Field.SetBinding(Binding);
						FUAFArrayBindingSourceStruct Value;
						Field.GetValue(&Instance, Value);
						Expect(Value.Floats == TArray<float>{ 1.f, 2.f }, SourceName, TEXT("the derived struct reads as its base part"));
					});
			});
	}
};

// Setting a variable from a value of another type converts the caller's value into the variable, as reads do
TEST_CLASS(FVariableSetConversionTests, "Animation.UAF.Functional")
{
	TEST_METHOD(SetVariable_DoubleIntoFloatVariable_Converts)
	{
		TestCommandBuilder
			.Do(TEXT("A double written to a float variable reads back as the same value"), [&]()
			{
				const FName VariableName(TEXT("FloatVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<float>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);
				const FAnimNextVariableReference Variable = FAnimNextVariableReference::FromName(VariableName, Asset);

				ASSERT_THAT(IsTrue(Instance.SetVariable(Variable, -3.25) == EPropertyBagResult::Success));
				float Value = 0.f;
				ASSERT_THAT(IsTrue(Instance.GetVariable(Variable, Value) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(Value == -3.25f));
			});
	}

	TEST_METHOD(SetVariable_FloatArrayIntoDoubleArrayVariable_Converts)
	{
		TestCommandBuilder
			.Do(TEXT("A TArray<float> written to a TArray<double> variable reads back element for element"), [&]()
			{
				const FName VariableName(TEXT("DoublesVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<double>>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);
				const FAnimNextVariableReference Variable = FAnimNextVariableReference::FromName(VariableName, Asset);

				// Three elements, none an integer power of two, so a reinterpreted or mis-strided copy can't match by accident
				ASSERT_THAT(IsTrue(Instance.SetVariable(Variable, TArray<float>{ 1.5f, -3.25f, 6.125f }) == EPropertyBagResult::Success));
				TArray<double> Values;
				ASSERT_THAT(IsTrue(Instance.GetVariable(Variable, Values) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(Values == TArray<double>{ 1.5, -3.25, 6.125 }));
			});
	}
};

TEST_CLASS(FBindableBoolBitfieldSubPropertyTests, "Animation.UAF.Functional")
{
	TEST_METHOD(FBindableBool_SubPropertyBitfieldLeaf_ResolvesCanonicalBool)
	{
		TestCommandBuilder
			.Do(TEXT("Each bitfield layout resolves to exactly 0 or 1, for both values, with inverted neighbors"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithBitfieldBoolVariable();
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				bool bAllCorrect = true;
				for (const TCHAR* Member : { TEXT("bLow"), TEXT("bMid"), TEXT("bHigh"), TEXT("bWide9") })
				{
					for (const bool bValue : { true, false })
					{
						const uint8 Raw = ResolveBitfieldBoolRaw(Instance, Asset, Member, MakeBitfieldBools(Member, bValue), bValue);
						bAllCorrect &= Assert.AreEqual(bValue ? 1 : 0, static_cast<int32>(Raw),
							FString::Printf(TEXT("%s = %s resolved to raw byte 0x%02X"), Member, bValue ? TEXT("true") : TEXT("false"), Raw));
					}
				}
				ASSERT_THAT(IsTrue(bAllCorrect));
			});
	}

#if UAF_TEST_BITFIELD_BOOL_PREFIX_BEHAVIOR
	TEST_METHOD(FBindableBool_SubPropertyBitfieldLeaf_PreFixBehavior)
	{
		TestCommandBuilder
			.Do(TEXT("Pins the pre-fix results: the leaf's own bit mask lands in the target byte"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithBitfieldBoolVariable();
				ASSERT_THAT(IsNotNull(Asset));

				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				bool bAllMatch = true;
				// bMid is bit 1, bHigh is bit 2 of their byte: the target receives the raw mask
				bAllMatch &= Assert.AreEqual(0x02, static_cast<int32>(ResolveBitfieldBoolRaw(Instance, Asset, TEXT("bMid"), MakeBitfieldBools(TEXT("bMid"), true), true)), TEXT("bMid = true"));
				bAllMatch &= Assert.AreEqual(0x04, static_cast<int32>(ResolveBitfieldBoolRaw(Instance, Asset, TEXT("bHigh"), MakeBitfieldBools(TEXT("bHigh"), true), true)), TEXT("bHigh = true"));
				// bWide9 is bit 1 of the second byte of its uint32 unit
				bAllMatch &= Assert.AreEqual(0x02, static_cast<int32>(ResolveBitfieldBoolRaw(Instance, Asset, TEXT("bWide9"), MakeBitfieldBools(TEXT("bWide9"), true), true)), TEXT("bWide9 = true"));
				// False reads stay correct before the fix, so an always-true mutation also fails this test
				bAllMatch &= Assert.AreEqual(0x00, static_cast<int32>(ResolveBitfieldBoolRaw(Instance, Asset, TEXT("bHigh"), MakeBitfieldBools(TEXT("bHigh"), false), false)), TEXT("bHigh = false"));
				ASSERT_THAT(IsTrue(bAllMatch));
			});
	}
#endif // UAF_TEST_BITFIELD_BOOL_PREFIX_BEHAVIOR
};

// FBindableContainer (arrays): each binding source resolves the whole container, mismatched shapes fall back to the
// constant instead of copying, pin text round-trips without the bag's generated layout struct, nested object
// references are reported to GC, and data saved in pre-container layouts loads into the constants.
TEST_CLASS(FBindableContainerTests, "Animation.UAF.Functional")
{
	TEST_METHOD(Container_VariableBinding_ResolvesFloatArray)
	{
		TestCommandBuilder
			.Do(TEXT("A TArray<float> variable resolves as the whole container"), [&]()
			{
				const FName VariableName(TEXT("FloatArrayVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<float>>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				const TArray<float> Source = { 1.f, 2.f, 3.f };
				ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), Source) == EPropertyBagResult::Success));

				FBindableContainer Field = FBindableContainer::Make<TArray<float>>();
				Field.SetConstantValue(TArray<float>{ 99.f });
				Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, VariableName, Asset));

				ASSERT_THAT(IsTrue(Field.GetValue<TArray<float>>(&Instance) == Source));
			});
	}
	TEST_METHOD(TypeOnlyArrayRead_BuildsDestinationProperty_AndResizes)
	{
		TestCommandBuilder
			.Do(TEXT("A converting array read with no destination property still resizes a pre-filled destination correctly"), [&]()
			{
				const FName VariableName(TEXT("FloatArrayVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<float>>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(VariableName, Asset);
				ASSERT_THAT(IsTrue(Instance.SetVariable(Reference, TArray<float>{ 1.5f, 2.5f }) == EPropertyBagResult::Success));

				// Shrinks from five elements; the destination property is built from the type
				TArray<double> Out = { 9.0, 9.0, 9.0, 9.0, 9.0 };
				const EPropertyBagResult Result = Instance.GetVariable(Reference, FAnimNextParamType::GetType<TArray<double>>(),
					TArrayView<uint8>(reinterpret_cast<uint8*>(&Out), sizeof(Out)));
				ASSERT_THAT(IsTrue(Result == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(Out == TArray<double>{ 1.5, 2.5 }));

				// Grows from empty
				TArray<double> Grown;
				ASSERT_THAT(IsTrue(Instance.GetVariable(Reference, FAnimNextParamType::GetType<TArray<double>>(),
					TArrayView<uint8>(reinterpret_cast<uint8*>(&Grown), sizeof(Grown))) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(Grown == TArray<double>{ 1.5, 2.5 }));
			});
	}

	TEST_METHOD(Container_VariableBinding_ResolvesObjectArray)
	{
		TestCommandBuilder
			.Do(TEXT("A TArray<TObjectPtr<UObject>> variable resolves as the whole container"), [&]()
			{
				const FName VariableName(TEXT("ObjectArrayVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<TObjectPtr<UObject>>>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				const TArray<TObjectPtr<UObject>> Source = MakeTestObjectList();
				ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), Source) == EPropertyBagResult::Success));

				FBindableContainer Field = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
				Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, VariableName, Asset));

				ASSERT_THAT(IsTrue(Field.GetValue<TArray<TObjectPtr<UObject>>>(&Instance) == Source));
			});
	}

	TEST_METHOD(Container_VariableBinding_ResolvesStructArrayWithObjects)
	{
		TestCommandBuilder
			.Do(TEXT("An array of structs holding object pointers resolves as the whole container"), [&]()
			{
				const FName VariableName(TEXT("ElementArrayVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<FUAFContainerElementStruct>>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				const TArray<FUAFContainerElementStruct> Source = {
					{ TEXT("Walk"), UUAFSystem::StaticClass(), 0.25f },
					{ TEXT("Run"), UPackage::StaticClass(), 0.75f } };
				ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), Source) == EPropertyBagResult::Success));

				FBindableContainer Field = FBindableContainer::Make<TArray<FUAFContainerElementStruct>>();
				Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, VariableName, Asset));

				ASSERT_THAT(IsTrue(Field.GetValue<TArray<FUAFContainerElementStruct>>(&Instance) == Source));
			});
	}

	TEST_METHOD(Container_SubPropertyBinding_ResolvesArrayMembers)
	{
		TestCommandBuilder
			.Do(TEXT("Array members of a struct variable resolve through sub-property bindings"), [&]()
			{
				const FName VariableName(TEXT("SourceStructVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<FUAFArrayBindingSourceStruct>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FUAFArrayBindingSourceStruct SourceStruct;
				SourceStruct.Floats = { 4.f, 5.f };
				SourceStruct.Objects = MakeTestObjectList();
				SourceStruct.Elements = { { TEXT("Idle"), UObject::StaticClass(), 1.f } };
				ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), SourceStruct) == EPropertyBagResult::Success));

				FBindableContainer FloatField = FBindableContainer::Make<TArray<float>>();
				FloatField.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, TEXT("Floats")));
				ASSERT_THAT(IsTrue(FloatField.GetValue<TArray<float>>(&Instance) == SourceStruct.Floats));

				FBindableContainer ObjectField = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
				ObjectField.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, TEXT("Objects")));
				ASSERT_THAT(IsTrue(ObjectField.GetValue<TArray<TObjectPtr<UObject>>>(&Instance) == SourceStruct.Objects));

				FBindableContainer ElementField = FBindableContainer::Make<TArray<FUAFContainerElementStruct>>();
				ElementField.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, TEXT("Elements")));
				ASSERT_THAT(IsTrue(ElementField.GetValue<TArray<FUAFContainerElementStruct>>(&Instance) == SourceStruct.Elements));
			});
	}

	TEST_METHOD(Container_ScalarObjectSubProperty_FallsBackToConstant)
	{
		TestCommandBuilder
			.Do(TEXT("A scalar object leaf is rejected for an array container instead of being copied over it"), [&]()
			{
				const FName VariableName(TEXT("SourceStructVar"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<FUAFArrayBindingSourceStruct>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FUAFArrayBindingSourceStruct SourceStruct;
				SourceStruct.SingleObject = UUAFSystem::StaticClass();
				ASSERT_THAT(IsTrue(Instance.SetVariable(FAnimNextVariableReference::FromName(VariableName, Asset), SourceStruct) == EPropertyBagResult::Success));

				const TArray<TObjectPtr<UObject>> Constant = { UPackage::StaticClass() };
				FBindableContainer Field = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
				Field.SetConstantValue(Constant);
				Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, TEXT("SingleObject")));

				ASSERT_THAT(IsTrue(Field.GetValue<TArray<TObjectPtr<UObject>>>(&Instance) == Constant));
			});
	}
	TEST_METHOD(Container_FunctionBinding_ResolvesFloatArray)
	{
		TestCommandBuilder
			.Do(TEXT("A function returning TArray<float> resolves as the whole container"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetFloats"), TEXT("TArray<float>"), TEXT("(1.000000,2.000000)"));
				ASSERT_THAT(IsNotNull(Asset));
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FBindableContainer Field = FBindableContainer::Make<TArray<float>>();
				Field.SetConstantValue(TArray<float>{ 99.f });
				Field.SetBinding(MakeFunctionBinding(TEXT("GetFloats"), Asset));

				ASSERT_THAT(IsTrue(Field.GetValue<TArray<float>>(&Instance) == TArray<float>{ 1.f, 2.f }));
			});
	}
	TEST_METHOD(Container_TextRoundTrip_RestoresTypeValuesAndBinding)
	{
		TestCommandBuilder
			.Do(TEXT("Pin text round-trips into an untyped container: declared type, element values and binding survive"), [&]()
			{
				FBindableContainer Source = FBindableContainer::Make<TArray<FUAFContainerElementStruct>>();
				const TArray<FUAFContainerElementStruct> Elements = {
					{ TEXT("A (quoted, with parens)"), UUAFSystem::StaticClass(), 0.5f },
					{ TEXT("B"), nullptr, 2.f } };
				Source.SetConstantValue(Elements);
				UUAFSystem* BindingAsset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<FUAFContainerElementStruct>>(), TEXT("SomeVar"));
				Source.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, TEXT("SomeVar"), BindingAsset));

				FString Text;
				FBindableContainer::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr, /*bAllowNativeOverride*/ true);

				FBindableContainer Imported;
				const TCHAR* Buffer = *Text;
				ASSERT_THAT(IsNotNull(FBindableContainer::StaticStruct()->ImportText(Buffer, &Imported, nullptr, PPF_None, GLog, TEXT("FBindableContainer"), /*bAllowNativeOverride*/ true)));

				ASSERT_THAT(IsTrue(Imported.GetValueType() == Source.GetValueType()));
				const TArray<FUAFContainerElementStruct>* ImportedElements = Imported.GetConstantValuePtr<TArray<FUAFContainerElementStruct>>();
				ASSERT_THAT(IsNotNull(ImportedElements));
				ASSERT_THAT(IsTrue(*ImportedElements == Elements));
				ASSERT_THAT(IsTrue(Imported.HasBinding()));
				ASSERT_THAT(IsTrue(Imported.GetBinding()->SourceVariable.GetName() == FName(TEXT("SomeVar"))));
				ASSERT_THAT(IsTrue(FBindableContainer::StaticStruct()->CompareScriptStruct(&Imported, &Source, PPF_None)));
			});
	}

	TEST_METHOD(Container_TextRoundTrip_ElementBindingsStayWithElements)
	{
		TestCommandBuilder
			.Do(TEXT("Elements that hold bindables keep their own bindings, and the container keeps its binding"), [&]()
			{
				UUAFSystem* BindingAsset = CreateAssetWithVariable(FAnimNextParamType::GetType<float>(), TEXT("ElementVar"));

				FUAFBindableElementStruct Element;
				Element.Weight.SetConstantValue(0.5f);
				Element.Weight.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, TEXT("ElementVar"), BindingAsset));

				FBindableContainer Source = FBindableContainer::Make<TArray<FUAFBindableElementStruct>>();
				Source.SetConstantValue(TArray<FUAFBindableElementStruct>{ Element });
				Source.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, TEXT("ContainerVar"), BindingAsset));

				FString Text;
				FBindableContainer::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr, /*bAllowNativeOverride*/ true);

				FBindableContainer Imported;
				const TCHAR* Buffer = *Text;
				ASSERT_THAT(IsNotNull(FBindableContainer::StaticStruct()->ImportText(Buffer, &Imported, nullptr, PPF_None, GLog, TEXT("FBindableContainer"), /*bAllowNativeOverride*/ true)));

				ASSERT_THAT(IsTrue(Imported.HasBinding()));
				ASSERT_THAT(IsTrue(Imported.GetBinding()->SourceVariable.GetName() == FName(TEXT("ContainerVar"))));
				const TArray<FUAFBindableElementStruct>* ImportedElements = Imported.GetConstantValuePtr<TArray<FUAFBindableElementStruct>>();
				ASSERT_THAT(IsNotNull(ImportedElements));
				ASSERT_THAT(AreEqual(1, ImportedElements->Num()));
				ASSERT_THAT(IsTrue((*ImportedElements)[0].Weight.HasBinding()));
				ASSERT_THAT(IsTrue((*ImportedElements)[0].Weight.GetBinding()->SourceVariable.GetName() == FName(TEXT("ElementVar"))));
			});
	}

	TEST_METHOD(Container_TextRoundTrip_StringsWithUnbalancedParens)
	{
		TestCommandBuilder
			.Do(TEXT("A ')' inside a string element doesn't end the struct text early"), [&]()
			{
				const TArray<FString> Strings = { TEXT("x)"), TEXT("y") };
				FBindableContainer Source = FBindableContainer::Make<TArray<FString>>();
				Source.SetConstantValue(Strings);
				UUAFSystem* BindingAsset = CreateAssetWithVariable(FAnimNextParamType::GetType<TArray<FString>>(), TEXT("SomeVar"));
				Source.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, TEXT("SomeVar"), BindingAsset));

				FString Text;
				FBindableContainer::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr, /*bAllowNativeOverride*/ true);

				FBindableContainer Imported;
				const TCHAR* Buffer = *Text;
				ASSERT_THAT(IsNotNull(FBindableContainer::StaticStruct()->ImportText(Buffer, &Imported, nullptr, PPF_None, GLog, TEXT("FBindableContainer"), /*bAllowNativeOverride*/ true)));

				const TArray<FString>* ImportedStrings = Imported.GetConstantValuePtr<TArray<FString>>();
				ASSERT_THAT(IsNotNull(ImportedStrings));
				ASSERT_THAT(IsTrue(*ImportedStrings == Strings));
				ASSERT_THAT(IsTrue(Imported.HasBinding()));
				ASSERT_THAT(IsTrue(Imported.GetBinding()->SourceVariable.GetName() == FName(TEXT("SomeVar"))));
			});
	}

	TEST_METHOD(Container_NestedObjectReferences_AreReportedToGC)
	{
		TestCommandBuilder
			.Do(TEXT("Object pointers inside struct elements of the constant are collected as references"), [&]()
			{
				UObject* Target = NewObject<UUAFSystemFactory>(GetTransientPackage());
				FBindableContainer Container = FBindableContainer::Make<TArray<FUAFContainerElementStruct>>();
				Container.SetConstantValue(TArray<FUAFContainerElementStruct>{ { TEXT("Held"), Target, 1.f } });

				TArray<UObject*> Found;
				FReferenceFinder Finder(Found);
				Finder.AddPropertyReferencesWithStructARO(FBindableContainer::StaticStruct(), &Container);

				ASSERT_THAT(IsTrue(Found.Contains(Target)));
			});
	}

	TEST_METHOD(Container_TypedAccess_ChecksElementType)
	{
		TestCommandBuilder
			.Do(TEXT("Typed access refuses a different element type and allows reading object elements as a base class"), [&]()
			{
				const FBindableContainer Floats = FBindableContainer::Make<TArray<float>>();
				ASSERT_THAT(IsNotNull(Floats.GetConstantValuePtr<TArray<float>>()));
				ASSERT_THAT(IsNull(Floats.GetConstantValuePtr<TArray<int32>>()));
				ASSERT_THAT(IsNull(Floats.GetConstantValuePtr<TArray<double>>()));

				const FBindableContainer Systems = FBindableContainer::Make<TArray<TObjectPtr<UUAFSystem>>>();
				ASSERT_THAT(IsTrue(Systems.IsReadCompatibleType(FAnimNextParamType::GetType<TArray<TObjectPtr<UObject>>>())));
				const FBindableContainer Objects = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
				ASSERT_THAT(IsFalse(Objects.IsReadCompatibleType(FAnimNextParamType::GetType<TArray<TObjectPtr<UUAFSystem>>>())));
			});
	}


	TEST_METHOD(Container_SetConstantValue_OnlyAcceptsElementsOfTheDeclaredClass)
	{
		TestCommandBuilder
			.Do(TEXT("Writes refuse base-class elements (a downcast) and accept derived-class elements (an upcast)"), [&]()
			{
				// A UUAFSystem container must not take TArray<UObject*> writes (SetConstantValue ensures on them, so only the check is
				// exercised here), and may still be read as TArray<UObject*>
				const FBindableContainer SystemsField = FBindableContainer::Make<TArray<TObjectPtr<UUAFSystem>>>();
				ASSERT_THAT(IsFalse(SystemsField.IsWriteCompatibleType(FAnimNextParamType::GetType<TArray<TObjectPtr<UObject>>>())));
				ASSERT_THAT(IsTrue(SystemsField.IsReadCompatibleType(FAnimNextParamType::GetType<TArray<TObjectPtr<UObject>>>())));

				// A UObject container accepts UUAFSystem elements
				const TArray<TObjectPtr<UUAFSystem>> Systems = { GetMutableDefault<UUAFSystem>() };
				FBindableContainer ObjectsField = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
				ASSERT_THAT(IsTrue(ObjectsField.IsWriteCompatibleType(FAnimNextParamType::GetType<TArray<TObjectPtr<UUAFSystem>>>())));
				ObjectsField.SetConstantValue(Systems);
				const TArray<TObjectPtr<UObject>> Expected = { GetMutableDefault<UUAFSystem>() };
				const TArray<TObjectPtr<UObject>>* StoredObjects = ObjectsField.GetConstantValuePtr<TArray<TObjectPtr<UObject>>>();
				ASSERT_THAT(IsTrue(StoredObjects && *StoredObjects == Expected));
			});
	}
	TEST_METHOD(LegacyArrayLayouts_Load_IntoContainerConstants)
	{
		TestCommandBuilder
			.Do(TEXT("Plain object/float/struct arrays and TArray<FBindableObject> saved earlier load into container constants"), [&]()
			{
				FUAFLegacyArrayLayoutStruct Legacy;
				Legacy.Databases = MakeTestObjectList();
				Legacy.Floats = { 7.f, 8.f };
				Legacy.Elements = { { TEXT("Saved"), UPackage::StaticClass(), 3.f } };
				for (const TObjectPtr<UObject>& Object : Legacy.Databases)
				{
					FBindableObject& Element = Legacy.BindableDatabases.AddDefaulted_GetRef();
					Element.SetConstantValue(Object);
				}

				TArray<uint8> Bytes;
				{
					FMemoryWriter Writer(Bytes);
					FObjectAndNameAsStringProxyArchive WriterProxy(Writer, /*bInLoadIfFindFails*/ false);
					FUAFLegacyArrayLayoutStruct::StaticStruct()->SerializeTaggedProperties(WriterProxy, reinterpret_cast<uint8*>(&Legacy), FUAFLegacyArrayLayoutStruct::StaticStruct(), nullptr);
				}

				FUAFBindableArrayLayoutStruct Loaded;
				{
					FMemoryReader Reader(Bytes);
					FObjectAndNameAsStringProxyArchive ReaderProxy(Reader, /*bInLoadIfFindFails*/ false);
					FUAFBindableArrayLayoutStruct::StaticStruct()->SerializeTaggedProperties(ReaderProxy, reinterpret_cast<uint8*>(&Loaded), FUAFBindableArrayLayoutStruct::StaticStruct(), nullptr);
				}

				const TArray<TObjectPtr<UObject>>* Databases = Loaded.Databases.GetConstantValuePtr<TArray<TObjectPtr<UObject>>>();
				const TArray<TObjectPtr<UObject>>* BindableDatabases = Loaded.BindableDatabases.GetConstantValuePtr<TArray<TObjectPtr<UObject>>>();
				const TArray<float>* Floats = Loaded.Floats.GetConstantValuePtr<TArray<float>>();
				const TArray<FUAFContainerElementStruct>* Elements = Loaded.Elements.GetConstantValuePtr<TArray<FUAFContainerElementStruct>>();
				ASSERT_THAT(IsTrue(Databases && *Databases == Legacy.Databases));
				ASSERT_THAT(IsTrue(BindableDatabases && *BindableDatabases == Legacy.Databases));
				ASSERT_THAT(IsTrue(Floats && *Floats == Legacy.Floats));
				ASSERT_THAT(IsTrue(Elements && *Elements == Legacy.Elements));
			});
	}

	TEST_METHOD(DeclaredType_DeltaLoad_ConvertsSavedValues)
	{
		TestCommandBuilder
			.Do(TEXT("Delta-saved data from an older declared type converts into the new declared type on load"), [&]()
			{
				// The type fields equal the saved owner's default, so only the bag is saved
				FUAFFloatContainerOwner Saved;
				Saved.Values.SetConstantValue(TArray<float>{ 1.f, 2.f });
				const FUAFFloatContainerOwner SavedDefaults;
				TArray<uint8> Bytes;
				{
					FMemoryWriter Writer(Bytes);
					FObjectAndNameAsStringProxyArchive WriterProxy(Writer, /*bInLoadIfFindFails*/ false);
					FUAFFloatContainerOwner::StaticStruct()->SerializeTaggedProperties(WriterProxy, reinterpret_cast<uint8*>(&Saved),
						FUAFFloatContainerOwner::StaticStruct(), reinterpret_cast<const uint8*>(&SavedDefaults));
				}

				FUAFDoubleContainerOwner Loaded;
				const FUAFDoubleContainerOwner LoadedDefaults;
				{
					FMemoryReader Reader(Bytes);
					FObjectAndNameAsStringProxyArchive ReaderProxy(Reader, /*bInLoadIfFindFails*/ false);
					FUAFDoubleContainerOwner::StaticStruct()->SerializeTaggedProperties(ReaderProxy, reinterpret_cast<uint8*>(&Loaded),
						FUAFDoubleContainerOwner::StaticStruct(), reinterpret_cast<const uint8*>(&LoadedDefaults));
				}

				// Checked before any read, so a bag left in the old layout fails here instead of being read as the wrong type
				ASSERT_THAT(IsTrue(FAnimNextParamType::FromProperty(Loaded.Values.GetValueProperty()) == FAnimNextParamType::GetType<TArray<double>>()));
				ASSERT_THAT(IsTrue(Loaded.Values.GetValueType() == FAnimNextParamType::GetType<TArray<double>>()));
				const TArray<double>* Values = Loaded.Values.GetConstantValuePtr<TArray<double>>();
				ASSERT_THAT(IsTrue(Values && *Values == TArray<double>{ 1.0, 2.0 }));
			});
	}

	TEST_METHOD(DeclaredType_FullLoad_KeepsDeclaredType)
	{
		TestCommandBuilder
			.Do(TEXT("Data saved with its type fields (no defaults, as in an instanced struct) keeps the declared type on load"), [&]()
			{
				FUAFFloatContainerOwner Saved;
				Saved.Values.SetConstantValue(TArray<float>{ 1.f, 2.f });
				TArray<uint8> Bytes;
				{
					FMemoryWriter Writer(Bytes);
					FObjectAndNameAsStringProxyArchive WriterProxy(Writer, /*bInLoadIfFindFails*/ false);
					FUAFFloatContainerOwner::StaticStruct()->SerializeTaggedProperties(WriterProxy, reinterpret_cast<uint8*>(&Saved),
						FUAFFloatContainerOwner::StaticStruct(), nullptr);
				}

				FUAFDoubleContainerOwner Loaded;
				{
					FMemoryReader Reader(Bytes);
					FObjectAndNameAsStringProxyArchive ReaderProxy(Reader, /*bInLoadIfFindFails*/ false);
					FUAFDoubleContainerOwner::StaticStruct()->SerializeTaggedProperties(ReaderProxy, reinterpret_cast<uint8*>(&Loaded),
						FUAFDoubleContainerOwner::StaticStruct(), nullptr);
				}

				ASSERT_THAT(IsTrue(Loaded.Values.GetValueType() == FAnimNextParamType::GetType<TArray<double>>()));
				ASSERT_THAT(IsTrue(FAnimNextParamType::FromProperty(Loaded.Values.GetValueProperty()) == FAnimNextParamType::GetType<TArray<double>>()));
				const TArray<double>* Values = Loaded.Values.GetConstantValuePtr<TArray<double>>();
				ASSERT_THAT(IsTrue(Values && *Values == TArray<double>{ 1.0, 2.0 }));
			});
	}

	TEST_METHOD(DeclaredType_Paste_ConvertsIntoDeclaredType)
	{
		TestCommandBuilder
			.Do(TEXT("Pasting another container's text keeps the declared type and converts the pasted values into it"), [&]()
			{
				FBindableContainer Source = FBindableContainer::Make<TArray<float>>();
				Source.SetConstantValue(TArray<float>{ 1.f, 2.f });
				FString Text;
				FBindableContainer::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr, /*bAllowNativeOverride*/ true);

				FBindableContainer Target = FBindableContainer::Make<TArray<double>>();
				const TCHAR* Buffer = *Text;
				ASSERT_THAT(IsNotNull(FBindableContainer::StaticStruct()->ImportText(Buffer, &Target, nullptr, PPF_None, GLog, TEXT("FBindableContainer"), /*bAllowNativeOverride*/ true)));

				ASSERT_THAT(IsTrue(Target.GetValueType() == FAnimNextParamType::GetType<TArray<double>>()));
				const TArray<double>* Values = Target.GetConstantValuePtr<TArray<double>>();
				ASSERT_THAT(IsTrue(Values && *Values == TArray<double>{ 1.0, 2.0 }));
			});
	}
};

// FBindableStruct: a function's struct return value is copied as its struct type, a binding that fails gives the constant,
// and falling back to an empty constant destroys the old value.
// The source structs hold arrays, so a raw copy would share their allocations.
TEST_CLASS(FBindableStructTests, "Animation.UAF.Functional")
{
	TEST_METHOD(EmptyConstant_ResetsValueWithoutLeaking)
	{
		TestCommandBuilder
			.Do(TEXT("Falling back to an empty constant destroys the old value before resetting it"), [this]()
			{
				FUAFLiveCountTestStruct Value;
				Value.Value = 5;
				const int32 NumLiveBefore = FUAFLiveCountTestStruct::NumLive;

				FBindableStruct Unbound(FUAFLiveCountTestStruct::StaticStruct());
				Unbound.GetValue(nullptr, Value);
				ASSERT_THAT(AreEqual(0, Value.Value));
				ASSERT_THAT(AreEqual(NumLiveBefore, FUAFLiveCountTestStruct::NumLive));

				// A binding without a source falls back the same way
				Value.Value = 5;
				FBindableStruct Bound(FUAFLiveCountTestStruct::StaticStruct());
				Bound.SetBinding(FUAFPropertyBinding());
				FUAFAssetInstance Instance;
				Bound.GetValue(&Instance, Value);
				ASSERT_THAT(AreEqual(0, Value.Value));
				ASSERT_THAT(AreEqual(NumLiveBefore, FUAFLiveCountTestStruct::NumLive));
			});
	}

	TEST_METHOD(FunctionReturningAnotherStruct_FallsBackToConstant)
	{
		TestCommandBuilder
			.Do(TEXT("A function returning a different struct of the same size gives the constant"), [this]()
			{
				const UScriptStruct* ReturnStruct = FUAFLiveCountTestStruct::StaticStruct();
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetSource"), ReturnStruct->GetStructCPPName(),
					TEXT("(Value=7)"), FName(ReturnStruct->GetPathName()));
				ASSERT_THAT(IsNotNull(Asset));
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				// Both are four bytes, so only the type tells them apart
				const FColor Constant(1, 2, 3, 4);
				FBindableStruct Field(Constant);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetSource"), Asset));

				TestRunner->AddExpectedError(TEXT("single-output copy-out failed for 'GetSource'"), EAutomationExpectedErrorFlags::Contains, 1);
				FColor Value;
				Field.GetValue(&Instance, Value);
				ASSERT_THAT(IsTrue(Value == Constant));
			});
	}

	TEST_METHOD(RawReturnIntoStructOwningMemory_IsRefused)
	{
		TestCommandBuilder
			.Do(TEXT("An untyped return value is not byte-copied out of a struct that owns memory"), [this]()
			{
				const UScriptStruct* ReturnStruct = FUAFArrayBindingSourceStruct::StaticStruct();
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetSource"), ReturnStruct->GetStructCPPName(),
					TEXT("(Floats=(1.000000,2.000000))"), FName(ReturnStruct->GetPathName()));
				ASSERT_THAT(IsNotNull(Asset));
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);
				FUAFRigVMComponent* Component = Instance.TryGetComponent<FUAFRigVMComponent>();
				ASSERT_THAT(IsNotNull(Component));

				FUAFArrayBindingSourceStruct Value;
				Value.Floats = { 99.f };
				UE::UAF::FFunctionArg ReturnValue = UE::UAF::FFunctionArg::ReturnValue(&Value, sizeof(Value));

				TestRunner->AddExpectedError(TEXT("single-output copy-out failed for 'GetSource'"), EAutomationExpectedErrorFlags::Contains, 1);
				const bool bCalled = Component->CallFunction(
					UE::UAF::FFunctionCall::ReturnValueFunctionCall(MakeFunctionBinding(TEXT("GetSource"), Asset).FunctionCall.GetFunction(), ReturnValue));
				ASSERT_THAT(IsFalse(bCalled));
				ASSERT_THAT(IsTrue(Value.Floats == TArray<float>{ 99.f }));
			});
	}

	TEST_METHOD(FunctionBinding_CopiesReturnValueAsStruct)
	{
		TestCommandBuilder
			.Do(TEXT("Each resolve of a function returning a struct gets its own copy of the struct's array"), [this]()
			{
				// RigVM finds basic types such as bool by object name, so the struct's sub-pins must not be named after them
				const UScriptStruct* ReturnStruct = FUAFArrayBindingSourceStruct::StaticStruct();
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetSource"), ReturnStruct->GetStructCPPName(),
					TEXT("(Floats=(1.000000,2.000000))"), FName(ReturnStruct->GetPathName()));
				ASSERT_THAT(IsNotNull(Asset));
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FUAFArrayBindingSourceStruct Constant;
				Constant.Floats = { 99.f };
				FBindableStruct Field(Constant);
				Field.SetBinding(MakeFunctionBinding(TEXT("GetSource"), Asset));

				FUAFArrayBindingSourceStruct First;
				Field.GetValue(&Instance, First);
				FUAFArrayBindingSourceStruct Second;
				Field.GetValue(&Instance, Second);

				ASSERT_THAT(IsTrue(First.Floats == TArray<float>{ 1.f, 2.f }));
				ASSERT_THAT(IsTrue(Second.Floats == TArray<float>{ 1.f, 2.f }));
				ASSERT_THAT(IsTrue(First.Floats.GetData() != Second.Floats.GetData()));
			});
	}

	TEST_METHOD(VariableOfAnotherStruct_FallsBackToConstant)
	{
		TestCommandBuilder
			.Do(TEXT("A variable holding a different struct type gives the constant"), [this]()
			{
				const FName VariableName(TEXT("Source"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<FUAFConversionSourceStruct>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FUAFArrayBindingSourceStruct Constant;
				Constant.Floats = { 99.f };
				FBindableStruct Field(Constant);
				Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::Variable, VariableName, Asset));

				FUAFArrayBindingSourceStruct Value;
				Field.GetValue(&Instance, Value);
				ASSERT_THAT(IsTrue(Value.Floats == TArray<float>{ 99.f }));
			});
	}

	TEST_METHOD(UnresolvedSubProperty_FallsBackToConstant)
	{
		TestCommandBuilder
			.Do(TEXT("A sub-property path that does not resolve gives the constant"), [this]()
			{
				const FName VariableName(TEXT("Source"));
				UUAFSystem* Asset = CreateAssetWithVariable(FAnimNextParamType::GetType<FUAFConversionSourceStruct>(), VariableName);
				FUAFAssetInstance Instance;
				FFixture::InitInstanceFromAsset(Instance, Asset);

				FUAFArrayBindingSourceStruct Constant;
				Constant.Floats = { 99.f };
				FBindableStruct Field(Constant);
				Field.SetBinding(MakeVariableSourceBinding(EUAFBindingSourceType::SubProperty, VariableName, Asset, TEXT("Missing")));

				FUAFArrayBindingSourceStruct Value;
				Field.GetValue(&Instance, Value);
				ASSERT_THAT(IsTrue(Value.Floats == TArray<float>{ 99.f }));
			});
	}
};

// A hosted instance (anim tree, State Tree, layer stack) has no frame delta of its own. Calls it makes into a System function
// must run with the System's delta and must not change the System's delta for the rest of its event.
TEST_CLASS(FFunctionCallDeltaTimeTests, "Animation.UAF.Functional")
{
	static constexpr float FrameDelta = 0.1f;

	// The instances aren't reported to GC and live until AFTER_EACH, so the objects they point at are held here
	TStrongObjectPtr<UUAFSystem> System;
	TStrongObjectPtr<UUAFComponent> HostComponent;
	TStrongObjectPtr<UUAFSystem> HostedAsset;
	TUniquePtr<FAnimNextModuleInstance> SystemInstance;
	TUniquePtr<FUAFAssetInstance> HostedInstance;

	// Builds a System whose context holds FrameDelta after its PrePhysics event, and an instance hosted under it
	bool BuildHostChain()
	{
		System.Reset(CreateAssetWithDeltaTimeFunction());
		HostComponent.Reset(NewObject<UUAFComponent>());
		HostedAsset.Reset(CreateEmptySystemAsset());
		if (!System.IsValid() || !HostedAsset.IsValid())
		{
			return false;
		}

		SystemInstance = MakeUnique<FAnimNextModuleInstance>(System.Get(), HostComponent.Get(), EAnimNextModuleInitMethod::None);
		FFixture::InitModuleInstance(*SystemInstance);
		SystemInstance->GetOrAddComponent<FUAFRigVMComponent>().CallEventByName(
			FAnimNextModuleContextData(*SystemInstance, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, FrameDelta));

		HostedInstance = MakeUnique<FUAFAssetInstance>(HostedAsset.Get(), SystemInstance.Get());
		[[maybe_unused]] FUAFRigVMComponent& HostedRigVMComponent = HostedInstance->GetOrAddComponent<FUAFRigVMComponent>();
		return true;
	}

	AFTER_EACH()
	{
		// The hosted instance points at the System instance, so it goes first, and the objects outlive both instances
		HostedInstance.Reset();
		SystemInstance.Reset();
		HostedAsset.Reset();
		HostComponent.Reset();
		System.Reset();
	}

	TEST_METHOD(HostedCallIntoSystemFunction_FunctionSeesSystemDeltaTime)
	{
		TestCommandBuilder.Do(TEXT("A System function bound on a hosted instance reads the System's frame delta"), [this]()
		{
			ASSERT_THAT(IsTrue(BuildHostChain()));
			ASSERT_THAT(IsNear(GetContextDeltaTime(*SystemInstance), FrameDelta, UE_KINDA_SMALL_NUMBER));
			ASSERT_THAT(IsNear(GetContextDeltaTime(*HostedInstance), 0.0f, UE_KINDA_SMALL_NUMBER));

			FBindableFloat Field;
			Field.SetConstantValue(-2.0f);
			Field.SetBinding(MakeFunctionBinding(TEXT("GetFrameDelta"), System.Get()));

			ASSERT_THAT(IsNear(Field.GetValue(HostedInstance.Get()), FrameDelta, UE_KINDA_SMALL_NUMBER));
		});
	}

	// Functions run on the System's delta, not the play-rate-scaled delta of the node they are bound on
	TEST_METHOD(HostedCallUnderAPlayRate_FunctionSeesSystemDeltaTime)
	{
		TestCommandBuilder.Do(TEXT("A System function bound on a hosted instance ignores the update's play rates"), [this]()
		{
			ASSERT_THAT(IsTrue(BuildHostChain()));

			FBindableFloat Field;
			Field.SetConstantValue(-2.0f);
			Field.SetBinding(MakeFunctionBinding(TEXT("GetFrameDelta"), System.Get()));

			float Value = 0.0f;
			{
				UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
				UE::UAF::FUAFAnimGraphUpdateContext Context(HostComponent.Get(), HostedInstance.Get(), GCReferences, FrameDelta);
				Context.PushPlayRate(2.0f);
				Value = Field.GetValue(HostedInstance.Get());
				// The context checks on destruction that its stacks are empty
				Context.PopPlayRate();
			}

			ASSERT_THAT(IsNear(Value, FrameDelta, UE_KINDA_SMALL_NUMBER));
		});
	}

	TEST_METHOD(HostedCallIntoSystemFunction_LeavesSystemDeltaTimeIntact)
	{
		TestCommandBuilder.Do(TEXT("A System function bound on a hosted instance does not change the System's delta for later nodes"), [this]()
		{
			ASSERT_THAT(IsTrue(BuildHostChain()));

			FBindableFloat Field;
			Field.SetConstantValue(-2.0f);
			Field.SetBinding(MakeFunctionBinding(TEXT("GetFrameDelta"), System.Get()));

			float Value = 0.0f;
			{
				UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
				UE::UAF::FUAFAnimGraphUpdateContext Context(HostComponent.Get(), HostedInstance.Get(), GCReferences, FrameDelta);
				Context.PushPlayRate(2.0f);
				Value = Field.GetValue(HostedInstance.Get());
				Context.PopPlayRate();
			}
			// A call that fails to dispatch returns the -2 constant and never touches the System, so it must be ruled out first
			ASSERT_THAT(IsNear(Value, FrameDelta, UE_KINDA_SMALL_NUMBER));

			ASSERT_THAT(IsNear(GetContextDeltaTime(*SystemInstance), FrameDelta, UE_KINDA_SMALL_NUMBER));
		});
	}

	TEST_METHOD(SameInstanceCallIntoSystemFunction_SeesSystemDeltaTime)
	{
		TestCommandBuilder.Do(TEXT("A System function bound on the System itself still reads the System's frame delta"), [this]()
		{
			ASSERT_THAT(IsTrue(BuildHostChain()));

			FBindableFloat Field;
			Field.SetConstantValue(-2.0f);
			Field.SetBinding(MakeFunctionBinding(TEXT("GetFrameDelta"), System.Get()));

			ASSERT_THAT(IsNear(Field.GetValue(SystemInstance.Get()), FrameDelta, UE_KINDA_SMALL_NUMBER));
			ASSERT_THAT(IsNear(GetContextDeltaTime(*SystemInstance), FrameDelta, UE_KINDA_SMALL_NUMBER));
		});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
