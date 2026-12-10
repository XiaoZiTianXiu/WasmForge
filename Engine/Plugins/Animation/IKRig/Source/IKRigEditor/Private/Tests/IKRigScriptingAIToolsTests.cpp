// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "IKRigScriptingTestUtils.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Toolsets/IKRetargetEvaluationToolset.h"
#include "Toolsets/IKRetargetOpToolset.h"
#include "Toolsets/IKRetargeterToolset.h"
#include "Toolsets/IKRigSolverToolset.h"
#include "Toolsets/IKRigToolset.h"
#include "ToolsetCore/ToolsetProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::IKRigEditor::Tests::AITools
{
	// One AI tool: the toolset class it is on, the script function it wraps, how many parameters it adds in front of that function's
	// (the asset, and the op name or solver index), and its access mode.
	struct FToolRow
	{
		const TCHAR* ToolsetClass;
		const TCHAR* Tool;
		const TCHAR* WrappedClass;
		const TCHAR* WrappedFunction;
		int32 AddedParams;
		const TCHAR* AccessMode;
	};

	static const FToolRow Tools[] =
	{
#include "IKRigToolsetsTable.inl"
	};

	static TArray<UClass*> GetToolsetClasses()
	{
		return { UIKRigToolset::StaticClass(), UIKRigSolverToolset::StaticClass(), UIKRetargeterToolset::StaticClass(),
			UIKRetargetOpToolset::StaticClass(), UIKRetargetEvaluationToolset::StaticClass() };
	}

	static UClass* FindClassByCppName(const TCHAR* InCppName)
	{
		// the table names classes as C++ does (UIKRigController); reflection drops the U
		return FindFirstObject<UClass>(InCppName + 1, EFindFirstObjectOptions::NativeFirst);
	}

	static TArray<FProperty*> GetParams(const UFunction* InFunction)
	{
		TArray<FProperty*> Params;
		for (TFieldIterator<FProperty> It(InFunction); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				Params.Add(*It);
			}
		}
		return Params;
	}

	/** Calls a static UToolsetRegistry function that takes InToolsetClass and returns a bool or an FString (the plugin is not a dependency). */
	static bool CallRegistryWithClass(UClass* InRegistryClass, const TCHAR* InFunctionName, UClass* InToolsetClass, bool* OutBool, FString* OutString)
	{
		UFunction* Function = InRegistryClass->FindFunctionByName(InFunctionName);
		FObjectPropertyBase* ClassParam = Function ? CastField<FObjectPropertyBase>(Function->FindPropertyByName(TEXT("InToolsetClass"))) : nullptr;
		FProperty* ReturnProperty = Function ? Function->GetReturnProperty() : nullptr;
		if (!ClassParam || !ReturnProperty)
		{
			return false;
		}
		TArray<uint8, TAlignedHeapAllocator<16>> Params;
		Params.SetNumZeroed(Function->ParmsSize);
		Function->InitializeStruct(Params.GetData());
		ClassParam->SetObjectPropertyValue_InContainer(Params.GetData(), InToolsetClass);
		InRegistryClass->GetDefaultObject()->ProcessEvent(Function, Params.GetData());
		bool bRead = false;
		if (const FBoolProperty* BoolReturn = CastField<FBoolProperty>(ReturnProperty); BoolReturn && OutBool)
		{
			*OutBool = BoolReturn->GetPropertyValue_InContainer(Params.GetData());
			bRead = true;
		}
		else if (const FStrProperty* StringReturn = CastField<FStrProperty>(ReturnProperty); StringReturn && OutString)
		{
			*OutString = StringReturn->GetPropertyValue_InContainer(Params.GetData());
			bRead = true;
		}
		Function->DestroyStruct(Params.GetData());
		return bRead;
	}

	// The refusals the behaviour test makes on purpose: each logs a warning (LogIKRigEditor) and raises a script error (LogScript).
	static void ExpectToolRefusals(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("No IK Rig was given"), TEXT("No IK Retargeter was given"), TEXT("Op does not exist"), TEXT("is not a FK Chains op"),
			TEXT("Solver does not exist at index"), TEXT("is not a Limb solver"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAIToolsSurfaceTest, "Animation.IKRig.Scripting.AITools.Surface", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Every tool is a static, PythonCallable and AICallable function with the reviewed access mode, and no toolset has a tool the table lacks.
bool FIKRigAIToolsSurfaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests::AITools;

	int32 NumTools = 0;
	for (UClass* ToolsetClass : GetToolsetClasses())
	{
		TestTrue(*FString::Printf(TEXT("%s is a toolset provider"), *ToolsetClass->GetName()), ToolsetClass->ImplementsInterface(UToolsetProvider::StaticClass()));

		TMap<FString, const FToolRow*> Expected;
		for (const FToolRow& Row : Tools)
		{
			if (FString(Row.ToolsetClass).RightChop(1) == ToolsetClass->GetName())
			{
				Expected.Add(Row.Tool, &Row);
			}
		}

		int32 NumOnClass = 0;
		for (TFieldIterator<UFunction> It(ToolsetClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			const UFunction* Function = *It;
			if (!Function->HasMetaData(TEXT("AICallable")))
			{
				continue;
			}
			++NumOnClass;
			const FString Name = FString::Printf(TEXT("%s.%s"), *ToolsetClass->GetName(), *Function->GetName());
			const FToolRow* const* Row = Expected.Find(Function->GetName());
			if (!TestNotNull(*FString::Printf(TEXT("%s is in the reviewed table"), *Name), Row))
			{
				continue;
			}
			TestTrue(*FString::Printf(TEXT("%s is static"), *Name), Function->HasAnyFunctionFlags(FUNC_Static));
			TestTrue(*FString::Printf(TEXT("%s is PythonCallable"), *Name), Function->HasMetaData(TEXT("PythonCallable")));
			TestFalse(*FString::Printf(TEXT("%s is not BlueprintCallable"), *Name), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestEqual(*FString::Printf(TEXT("%s access mode"), *Name), Function->GetMetaData(TEXT("AIAccessMode")), FString((*Row)->AccessMode));
			TestFalse(*FString::Printf(TEXT("%s has a description"), *Name), Function->GetMetaData(TEXT("ToolTip")).IsEmpty());
		}
		TestEqual(*FString::Printf(TEXT("%s has exactly the reviewed tools"), *ToolsetClass->GetName()), NumOnClass, Expected.Num());
		NumTools += NumOnClass;
	}
	TestEqual(TEXT("Number of AI tools"), NumTools, static_cast<int32>(UE_ARRAY_COUNT(Tools)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAIToolsMatchWrappedFunctionsTest, "Animation.IKRig.Scripting.AITools.MatchWrappedFunctions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Each tool takes the parameters of the script function it wraps, with the same names and types, after the ones it adds, and returns the
// same type, so a tool stays in step with its function when the function changes.
bool FIKRigAIToolsMatchWrappedFunctionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests::AITools;

	for (const FToolRow& Row : Tools)
	{
		const FString Name = FString::Printf(TEXT("%s.%s"), Row.ToolsetClass, Row.Tool);
		UClass* ToolsetClass = FindClassByCppName(Row.ToolsetClass);
		UClass* WrappedClass = FindClassByCppName(Row.WrappedClass);
		const UFunction* Tool = ToolsetClass ? ToolsetClass->FindFunctionByName(Row.Tool) : nullptr;
		const UFunction* Wrapped = WrappedClass ? WrappedClass->FindFunctionByName(Row.WrappedFunction) : nullptr;
		TestNotNull(*FString::Printf(TEXT("%s exists"), *Name), Tool);
		TestNotNull(*FString::Printf(TEXT("%s wraps %s.%s, which exists"), *Name, Row.WrappedClass, Row.WrappedFunction), Wrapped);
		if (!Tool || !Wrapped)
		{
			continue;
		}

		const TArray<FProperty*> ToolParams = GetParams(Tool);
		const TArray<FProperty*> WrappedParams = GetParams(Wrapped);
		if (!TestEqual(*FString::Printf(TEXT("%s parameter count"), *Name), ToolParams.Num(), WrappedParams.Num() + Row.AddedParams))
		{
			continue;
		}
		for (int32 Index = 0; Index < WrappedParams.Num(); ++Index)
		{
			const FProperty* ToolParam = ToolParams[Index + Row.AddedParams];
			const FProperty* WrappedParam = WrappedParams[Index];
			TestEqual(*FString::Printf(TEXT("%s parameter %d name"), *Name, Index), ToolParam->GetFName(), WrappedParam->GetFName());
			TestTrue(*FString::Printf(TEXT("%s parameter %s type"), *Name, *WrappedParam->GetName()), ToolParam->SameType(WrappedParam));
		}
		const FProperty* ToolReturn = Tool->GetReturnProperty();
		const FProperty* WrappedReturn = Wrapped->GetReturnProperty();
		TestEqual(*FString::Printf(TEXT("%s returns a value when its function does"), *Name), ToolReturn != nullptr, WrappedReturn != nullptr);
		if (ToolReturn && WrappedReturn)
		{
			TestTrue(*FString::Printf(TEXT("%s return type"), *Name), ToolReturn->SameType(WrappedReturn));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAIToolsCallTheControllersTest, "Animation.IKRig.Scripting.AITools.CallTheControllers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The tools edit and read the asset they are given through its controller, find ops by name and solvers by index, and refuse a missing
// asset, an unknown op or solver, and an op or solver of another type.
bool FIKRigAIToolsCallTheControllersTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::AITools;
	ExpectToolRefusals(*this);

	// IK Rig
	FTestCharacter Character;
	UIKRigDefinition* IKRig = Character.IKRig.Get();
	FName Chain;
	TestRaisedNothing(*this, TEXT("AddRetargetChain"), CaptureScriptErrors([&]() { Chain = UIKRigToolset::AddRetargetChain(IKRig, TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None); }));
	TestEqual(TEXT("AddRetargetChain adds the chain"), Chain, FName(TEXT("Spine")));
	TestEqual(TEXT("The controller sees the chain the tool added"), Character.RigController->GetRetargetChainStartBone(TEXT("Spine")), FName(TEXT("Spine")));
	TestEqual(TEXT("GetRetargetChains reads it back"), UIKRigToolset::GetRetargetChains(IKRig).Num(), 1);
	TestEqual(TEXT("GetRetargetRoot reads the rig"), UIKRigToolset::GetRetargetRoot(IKRig), FName(TEXT("Pelvis")));
	TestTrue(TEXT("A tool refuses a missing IK Rig"), CaptureScriptErrors([&]() { UIKRigToolset::GetRetargetRoot(nullptr); }).Contains(TEXT("No IK Rig was given")));

	// solvers, by index
	int32 SolverIndex = INDEX_NONE;
	TestRaisedNothing(*this, TEXT("AddSolver"), CaptureScriptErrors([&]() { SolverIndex = UIKRigToolset::AddSolver(IKRig, TEXT("/Script/IKRig.IKRigFullBodyIKSolver")); }));
	if (TestEqual(TEXT("AddSolver adds a solver"), SolverIndex, 0))
	{
		FIKRigFBIKSettings Settings = UIKRigSolverToolset::GetFullBodyIKSolverSettings(IKRig, 0);
		Settings.Iterations = 17;
		TestRaisedNothing(*this, TEXT("SetFullBodyIKSolverSettings"), CaptureScriptErrors([&]() { UIKRigSolverToolset::SetFullBodyIKSolverSettings(IKRig, 0, Settings); }));
		TestEqual(TEXT("The solver settings are changed"), UIKRigSolverToolset::GetFullBodyIKSolverSettings(IKRig, 0).Iterations, 17);
		TestTrue(TEXT("A solver tool refuses an index with no solver"), CaptureScriptErrors([&]() { UIKRigSolverToolset::GetFullBodyIKSolverSettings(IKRig, 5); }).Contains(TEXT("Solver does not exist at index 5")));
		TestTrue(TEXT("A solver tool refuses a solver of another type"), CaptureScriptErrors([&]() { UIKRigSolverToolset::GetLimbSolverSettings(IKRig, 0); }).Contains(TEXT("is not a Limb solver")));
	}

	// retargeter and ops, by name
	FTestRetargeter Retargeter;
	UIKRetargeter* Asset = Retargeter.Retargeter.Get();
	TestRaisedNothing(*this, TEXT("AddDefaultOps"), CaptureScriptErrors([&]() { UIKRetargeterToolset::AddDefaultOps(Asset); }));
	TestTrue(TEXT("AddDefaultOps adds ops"), UIKRetargeterToolset::GetNumRetargetOps(Asset) > 0);
	FName PelvisOp;
	for (int32 OpIndex = 0; OpIndex < UIKRetargeterToolset::GetNumRetargetOps(Asset); ++OpIndex)
	{
		const FName OpName = UIKRetargeterToolset::GetOpName(Asset, OpIndex);
		if (UIKRetargeterToolset::GetOpTypeByName(Asset, OpName).Contains(TEXT("PelvisMotion")))
		{
			PelvisOp = OpName;
		}
	}
	if (TestFalse(TEXT("The default ops include a Pelvis Motion op"), PelvisOp.IsNone()))
	{
		TestRaisedNothing(*this, TEXT("SetPelvisMotionOpSourcePelvisBone"), CaptureScriptErrors([&]() { UIKRetargetOpToolset::SetPelvisMotionOpSourcePelvisBone(Asset, PelvisOp, TEXT("Spine")); }));
		TestEqual(TEXT("The op tool changes the op"), UIKRetargetOpToolset::GetPelvisMotionOpSourcePelvisBone(Asset, PelvisOp), FName(TEXT("Spine")));
		TestTrue(TEXT("An op tool refuses an op of another type"), CaptureScriptErrors([&]() { UIKRetargetOpToolset::GetFKChainsOpSettings(Asset, PelvisOp); }).Contains(TEXT("is not a FK Chains op")));
	}
	TestTrue(TEXT("An op tool refuses an unknown op"), CaptureScriptErrors([&]() { UIKRetargetOpToolset::GetPelvisMotionOpSettings(Asset, TEXT("NoSuchOp")); }).Contains(TEXT("Op does not exist")));
	TestTrue(TEXT("A tool refuses a missing retargeter"), CaptureScriptErrors([&]() { UIKRetargeterToolset::GetNumRetargetOps(nullptr); }).Contains(TEXT("No IK Retargeter was given")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAIToolsRegistryTest, "Animation.IKRig.Scripting.AITools.Registry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// When the ToolsetRegistry plugin is loaded, IKRigEditor's toolsets are registered and list exactly the reviewed tools.
bool FIKRigAIToolsRegistryTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests::AITools;

	UClass* RegistryClass = FindObject<UClass>(nullptr, TEXT("/Script/ToolsetRegistry.ToolsetRegistry"));
	if (!RegistryClass)
	{
		AddInfo(TEXT("The ToolsetRegistry plugin is not loaded; the IK Rig toolsets register when it is."));
		return true;
	}
	for (UClass* ToolsetClass : GetToolsetClasses())
	{
		const FString ClassName = ToolsetClass->GetName();
		bool bRegistered = false;
		if (TestTrue(*FString::Printf(TEXT("%s registration can be queried"), *ClassName),
			CallRegistryWithClass(RegistryClass, TEXT("IsToolsetClassRegistered"), ToolsetClass, &bRegistered, nullptr)))
		{
			TestTrue(*FString::Printf(TEXT("%s is registered by IKRigEditor"), *ClassName), bRegistered);
		}
		FString SchemaJson;
		TSharedPtr<FJsonObject> Schema;
		const TArray<TSharedPtr<FJsonValue>>* SchemaTools = nullptr;
		if (TestTrue(*FString::Printf(TEXT("%s schema can be read"), *ClassName), CallRegistryWithClass(RegistryClass, TEXT("GetToolsetJsonSchema"), ToolsetClass, nullptr, &SchemaJson))
			&& TestTrue(*FString::Printf(TEXT("%s schema is JSON"), *ClassName), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(SchemaJson), Schema) && Schema.IsValid())
			&& TestTrue(*FString::Printf(TEXT("%s schema lists tools"), *ClassName), Schema->TryGetArrayField(TEXT("tools"), SchemaTools) && SchemaTools)
			&& SchemaTools)
		{
			int32 NumExpected = 0;
			for (const FToolRow& Row : Tools)
			{
				NumExpected += FString(Row.ToolsetClass).RightChop(1) == ClassName ? 1 : 0;
			}
			TestEqual(*FString::Printf(TEXT("%s schema lists every tool"), *ClassName), SchemaTools->Num(), NumExpected);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
