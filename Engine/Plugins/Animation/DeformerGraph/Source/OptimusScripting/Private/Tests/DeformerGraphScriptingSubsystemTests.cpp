// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DeformerGraphScriptingReflection.h"
#include "DeformerGraphScriptingSubsystem.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "OptimusComponentSource.h"
#include "OptimusDeformer.h"
#include "Tests/AutomationCommon.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::OptimusScripting::Tests
{
	UOptimusDeformer* CreateTransientDeformer()
	{
		UOptimusDeformer* Deformer = NewObject<UOptimusDeformer>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		// The asset factory adds the primary binding; data interface nodes read from it.
		Deformer->AddComponentBinding(nullptr, UOptimusComponentSourceBinding::GetPrimaryBindingName());
		return Deformer;
	}

	UDeformerGraphScriptingSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UDeformerGraphScriptingSubsystem>() : nullptr;
	}

	const FDeformerGraphPinInfo* FindPin(const FDeformerGraphNodeInfo& Node, const FString& PinName, const FString& Direction)
	{
		return Node.Pins.FindByPredicate([&PinName, &Direction](const FDeformerGraphPinInfo& Pin)
		{
			return Pin.Name == PinName && Pin.Direction == Direction;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingBuildAndCompileTest, "Plugins.DeformerGraph.Scripting.BuildAndCompile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingBuildAndCompileTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UOptimusDeformer* Deformer = CreateTransientDeformer();
	const FString Graph = TEXT("UpdateGraph");

	const FDeformerGraphNodeInfo Reader = Subsystem->AddNode(Deformer, Graph, TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D(0.0, 0.0));
	const FDeformerGraphNodeInfo Writer = Subsystem->AddNode(Deformer, Graph, TEXT("DataInterface/OptimusSkinnedMeshWriteDataInterface"), FVector2D(800.0, 0.0));
	const FDeformerGraphPinInfo* ReadPosition = FindPin(Reader, TEXT("Position"), TEXT("Output"));
	const FDeformerGraphPinInfo* WritePosition = FindPin(Writer, TEXT("Position"), TEXT("Input"));
	if (!TestNotNull(TEXT("Skinned mesh reader has a Position output"), ReadPosition) ||
		!TestNotNull(TEXT("Skinned mesh writer has a Position input"), WritePosition))
	{
		return false;
	}
	TestEqual(TEXT("Reader node type round-trips"), Reader.NodeType, FString(TEXT("DataInterface/OptimusSkinnedMeshDataInterface")));

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, Graph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(400.0, 0.0));
	TestTrue(TEXT("AddKernel returns a kernel"), Kernel.bIsKernel);

	const FString KernelInput = Subsystem->AddLinkWithNewPin(Deformer, ReadPosition->Path, Kernel.Path);
	TestFalse(TEXT("AddLinkWithNewPin returns the new pin"), KernelInput.IsEmpty());

	const FString KernelOutput = Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Output"), TEXT("OutPosition"), ReadPosition->DataType, TEXT("Vertex"));
	TestFalse(TEXT("AddKernelBinding returns the new pin"), KernelOutput.IsEmpty());
	Subsystem->AddLink(Deformer, KernelOutput, WritePosition->Path);

	Subsystem->SetKernelGroupSize(Deformer, Kernel.Path, FIntVector(32, 1, 1));
	const FDeformerGraphKernelInfo KernelInfo = Subsystem->GetKernelInfo(Deformer, Kernel.Path);
	TestEqual(TEXT("Kernel name"), KernelInfo.KernelName, FString(TEXT("Inflate")));
	TestEqual(TEXT("Kernel execution domain"), KernelInfo.ExecutionDomain, FString(TEXT("Vertex")));
	TestEqual(TEXT("Kernel group size"), KernelInfo.GroupSize, FIntVector(32, 1, 1));
	TestEqual(TEXT("Kernel has an input and an output binding"), KernelInfo.Bindings.Num(), 2);
	TestTrue(TEXT("Declarations list the output write function"), KernelInfo.Declarations.Contains(TEXT("WriteOutPosition")));

	// A constant unique to each run, so that the shaders are not in the cache and Compile has to wait for them
	Subsystem->SetKernelSource(Deformer, Kernel.Path, FString::Printf(TEXT("WriteOutPosition(Index, ReadPosition(Index) * (1.1f + 0.0f * %u.0f));"), FPlatformTime::Cycles()));
	TestTrue(TEXT("Kernel source is set"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).Source.Contains(TEXT("WriteOutPosition")));

	const FDeformerGraphNodeInfo Comment = Subsystem->AddComment(Deformer, Graph, TEXT("Inflate along normals"), FVector2D(-50.0, -50.0), FVector2D(1000.0, 300.0), FLinearColor::White);
	TestTrue(TEXT("AddComment returns a comment"), Comment.bIsComment && Comment.Comment == TEXT("Inflate along normals"));

	const FDeformerGraphGraphInfo GraphInfo = Subsystem->GetGraphInfo(Deformer, Graph);
	TestEqual(TEXT("Graph has four nodes"), GraphInfo.Nodes.Num(), 4);
	TestEqual(TEXT("Graph has two links"), GraphInfo.Links.Num(), 2);

	TStrongObjectPtr<UDeformerGraphCompileAsyncResult> Result(Subsystem->Compile(Deformer));
	if (!TestNotNull(TEXT("Compile returns a result"), Result.Get()))
	{
		return false;
	}
	// Shaders may already be cached, in which case the first Compile is complete
	if (!Result->bIsComplete)
	{
		AddExpectedErrorPlain(TEXT("[OperationFailed:Deformer] The deformer is still compiling."), EAutomationExpectedErrorFlags::Contains, 1);
		TestNull(TEXT("Compile refuses to start while the deformer is compiling"), Subsystem->Compile(Deformer));
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Result]()
	{
		if (!Result->bIsComplete)
		{
			return false;
		}
		for (const FDeformerGraphDiagnostic& Diagnostic : Result->Value.Diagnostics)
		{
			AddInfo(FString::Printf(TEXT("%s: %s (%s)"), *Diagnostic.Level, *Diagnostic.Message, *Diagnostic.NodePath));
		}
		TestTrue(TEXT("Compile completes without an error"), Result->Error.IsEmpty());
		TestTrue(TEXT("Deformer compiles"), Result->Value.bSucceeded);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingRenameTest, "Plugins.DeformerGraph.Scripting.Rename", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingRenameTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UOptimusDeformer* Deformer = CreateTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* VariableType = DataTypes.FindByPredicate([](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBeVariable;
	});
	if (!TestNotNull(TEXT("A data type is usable for variables"), VariableType))
	{
		return false;
	}

	const FString First = Subsystem->AddVariable(Deformer, TEXT("Offset"), VariableType->Name, FString());
	const FString Second = Subsystem->AddVariable(Deformer, TEXT("Strength"), VariableType->Name, FString());
	TestEqual(TEXT("Variable keeps its requested name"), First, FString(TEXT("Offset")));

	const FString Renamed = Subsystem->RenameVariable(Deformer, Second, TEXT("Offset"));
	TestNotEqual(TEXT("Renaming onto a taken name returns the unique final name"), Renamed, FString(TEXT("Offset")));
	TestTrue(TEXT("The returned name exists"), Subsystem->GetDeformerInfo(Deformer).Variables.ContainsByPredicate([&Renamed](const FDeformerGraphVariableInfo& Variable)
	{
		return Variable.Name == Renamed;
	}));

	const FString Trigger = Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Pulse"));
	TestEqual(TEXT("Trigger graph renamed"), Subsystem->RenameGraph(Deformer, Trigger, TEXT("Wave")), FString(TEXT("Wave")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingFunctionTest, "Plugins.DeformerGraph.Scripting.SubGraphToFunction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingFunctionTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UOptimusDeformer* Deformer = CreateTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = DataTypes.FindByPredicate([](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBePin;
	});
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}

	// Functions are built as sub-graphs, then converted.
	const FDeformerGraphNodeInfo SubGraphNode = Subsystem->AddNode(Deformer, TEXT("UpdateGraph"), TEXT("SubGraph/Offset"), FVector2D::ZeroVector);
	TestFalse(TEXT("The sub-graph node knows its graph"), SubGraphNode.SubGraphPath.IsEmpty());
	const FString InputPin = Subsystem->AddGraphBinding(Deformer, SubGraphNode.SubGraphPath, TEXT("Input"), TEXT("Amount"), PinType->Name, FString());
	TestFalse(TEXT("The signature input has a pin on the entry node"), InputPin.IsEmpty());

	constexpr bool bIsPublic = true;
	const FDeformerGraphNodeInfo FunctionNode = Subsystem->ConvertSubGraphToFunction(Deformer, SubGraphNode.Path, TEXT("ApplyOffset"), TEXT("Tests"), bIsPublic);
	TestEqual(TEXT("The function call replaces the sub-graph node"), FunctionNode.NodeType, FString(TEXT("Function/ApplyOffset")));

	const FDeformerGraphGraphInfo FunctionGraph = Subsystem->GetGraphInfo(Deformer, TEXT("ApplyOffset"));
	TestEqual(TEXT("The function keeps the signature"), FunctionGraph.Bindings.Num(), 1);
	TestTrue(TEXT("The function settings are applied"), FunctionGraph.bIsPublic && FunctionGraph.Category == TEXT("Tests"));

	AddExpectedErrorPlain(TEXT("[ReadOnly:GraphPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, TEXT("ApplyOffset"), TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D::ZeroVector);
	TestEqual(TEXT("Function graphs are read-only"), Subsystem->GetGraphInfo(Deformer, TEXT("ApplyOffset")).Nodes.Num(), FunctionGraph.Nodes.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingUndoTest, "Plugins.DeformerGraph.Scripting.UndoWithoutEditor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UOptimusDeformer* Deformer = CreateTransientDeformer();
	const FString Graph = TEXT("UpdateGraph");

	Subsystem->AddNode(Deformer, Graph, TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D::ZeroVector);
	TestEqual(TEXT("Node added"), Subsystem->GetGraphInfo(Deformer, Graph).Nodes.Num(), 1);

	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo removes the node, although no Deformer Graph editor is open"), Subsystem->GetGraphInfo(Deformer, Graph).Nodes.Num(), 0);

	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo adds the node back"), Subsystem->GetGraphInfo(Deformer, Graph).Nodes.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingErrorsTest, "Plugins.DeformerGraph.Scripting.Errors", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingErrorsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UOptimusDeformer* Deformer = CreateTransientDeformer();

	AddExpectedErrorPlain(TEXT("[NotFound:GraphPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetGraphInfo(Deformer, TEXT("NoSuchGraph"));

	AddExpectedErrorPlain(TEXT("[NotFound:NodePath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetNodeInfo(Deformer, TEXT("UpdateGraph/NoSuchNode"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, TEXT("UpdateGraph"), TEXT("NotAKind"), FVector2D::ZeroVector);
	TestEqual(TEXT("A failed AddNode adds nothing"), Subsystem->GetGraphInfo(Deformer, TEXT("UpdateGraph")).Nodes.Num(), 0);

	AddExpectedErrorPlain(TEXT("[NotFound:DataType]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddVariable(Deformer, TEXT("Offset"), TEXT("NoSuchType"), FString());

	AddExpectedErrorPlain(TEXT("[NotFound:VariableName]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameVariable(Deformer, TEXT("NoSuchVariable"), TEXT("Other"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameGraph(Deformer, TEXT("UpdateGraph"), TEXT("Other"));

	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = DataTypes.FindByPredicate([](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBePin;
	});
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, TEXT("UpdateGraph"), TEXT("K"), TEXT("Vertex"), FVector2D::ZeroVector);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Position"), PinType->Name, TEXT("NotADomain"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GroupSize]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetKernelGroupSize(Deformer, Kernel.Path, FIntVector(0, 1, 1));
	return true;
}

namespace UE::OptimusScripting::Tests
{
	/** Refuses every reference, as a UEFN project refuses e.g. free content referencing paid content. */
	class FRefuseAllReferencesFilter : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = INVTEXT("Refused by the test filter.");
			}
			return false;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingReferencesTest, "Plugins.DeformerGraph.Scripting.References", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingReferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Test mesh"), Mesh))
	{
		return false;
	}
	const FString FunctionNodeType = TEXT("Function//DeformerGraph/DeformerFunctions/DG_Function_LinearBlendSkin_PositionOnly.DG_Function_LinearBlendSkin_PositionOnly:LinearBlendSkin_PositionOnly");
	const FString SourcePath = TEXT("/DeformerGraph/SourceLibraries/DSL_Matrix");

	// Without a filter, as in UE projects, every reference is allowed.
	UOptimusDeformer* Allowed = CreateTransientDeformer();
	Subsystem->SetPreviewMesh(Allowed, Mesh);
	TestEqual(TEXT("The preview mesh is set without a filter"), Allowed->GetPreviewMesh(), Mesh);
	TestEqual(TEXT("A function of another deformer is added without a filter"), Subsystem->AddNode(Allowed, TEXT("UpdateGraph"), FunctionNodeType, FVector2D::ZeroVector).NodeType, FunctionNodeType);

	// Keep a filter a project may have registered, to restore it.
	const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = GEditor->OnMakeAssetReferenceFilter();
	GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
	{
		return MakeShared<FRefuseAllReferencesFilter>();
	});
	ON_SCOPE_EXIT
	{
		GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
	};

	UOptimusDeformer* Refused = CreateTransientDeformer();
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PreviewMesh]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetPreviewMesh(Refused, Mesh);
	TestNull(TEXT("A refused preview mesh is not set"), Refused->GetPreviewMesh());

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Refused, TEXT("UpdateGraph"), FunctionNodeType, FVector2D::ZeroVector);
	TestEqual(TEXT("A refused function is not added"), Subsystem->GetGraphInfo(Refused, TEXT("UpdateGraph")).Nodes.Num(), 0);

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Refused, TEXT("UpdateGraph"), TEXT("K"), TEXT("Vertex"), FVector2D::ZeroVector);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:SourcePaths]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetKernelAdditionalSources(Refused, Kernel.Path, { SourcePath });
	TestEqual(TEXT("A refused source is not set"), Subsystem->GetKernelInfo(Refused, Kernel.Path).AdditionalSources.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingReflectedMembersTest, "Plugins.DeformerGraph.Scripting.ReflectedMembers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingReflectedMembersTest::RunTest(const FString& Parameters)
{
	for (const FString& Member : UE::OptimusScripting::Private::FindMissingReflectedMembers())
	{
		AddError(FString::Printf(TEXT("OptimusCore has no %s, which DeformerGraphScriptingSubsystem.cpp reaches by name."), *Member));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingBindingEditsTest, "Plugins.DeformerGraph.Scripting.BindingEdits", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingBindingEditsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UOptimusDeformer* Deformer = CreateTransientDeformer();
	const FString Graph = TEXT("UpdateGraph");
	const FDeformerGraphNodeInfo Reader = Subsystem->AddNode(Deformer, Graph, TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D(0.0, 0.0));
	const FDeformerGraphPinInfo* ReadPosition = FindPin(Reader, TEXT("Position"), TEXT("Output"));
	if (!TestNotNull(TEXT("Skinned mesh reader has a Position output"), ReadPosition))
	{
		return false;
	}
	const FString PositionType = ReadPosition->DataType;
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* OtherType = DataTypes.FindByPredicate([&PositionType](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBePin && DataType.Name != PositionType;
	});
	if (!TestNotNull(TEXT("A second data type is usable for pins"), OtherType))
	{
		return false;
	}

	auto FindKernelBinding = [Subsystem, Deformer](const FString& NodePath, const FString& Name)
	{
		const FDeformerGraphKernelInfo KernelInfo = Subsystem->GetKernelInfo(Deformer, NodePath);
		const FDeformerGraphBindingInfo* Binding = KernelInfo.Bindings.FindByPredicate([&Name](const FDeformerGraphBindingInfo& Candidate)
		{
			return Candidate.Name == Name;
		});
		return Binding ? *Binding : FDeformerGraphBindingInfo();
	};

	// Kernel bindings: a primary input, an output and a secondary group input
	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, Graph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(400.0, 0.0));
	const FString InputPin = Subsystem->AddLinkWithNewPin(Deformer, ReadPosition->Path, Kernel.Path);
	const FString OutputPin = Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Output"), TEXT("OutPosition"), PositionType, TEXT("Vertex"));
	const FString GroupName = Subsystem->AddKernelInputGroup(Deformer, Kernel.Path, TEXT("Source"));
	const FString GroupPin = Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Rest"), PositionType, TEXT("Vertex"), GroupName);

	const FString RenamedInput = Subsystem->RenameBinding(Deformer, InputPin, TEXT("Origin"));
	TestEqual(TEXT("RenameBinding returns the pin of the renamed binding"), FindKernelBinding(Kernel.Path, TEXT("Origin")).PinPath, RenamedInput);
	TestTrue(TEXT("Renaming keeps the links"), Subsystem->GetGraphInfo(Deformer, Graph).Links.ContainsByPredicate([&RenamedInput](const FDeformerGraphLinkInfo& Link)
	{
		return Link.InputPinPath == RenamedInput;
	}));
	const FString RenamedOutput = Subsystem->RenameBinding(Deformer, OutputPin, TEXT("Result"));
	TestEqual(TEXT("A kernel output is renamed"), FindKernelBinding(Kernel.Path, TEXT("Result")).PinPath, RenamedOutput);
	Subsystem->RenameBinding(Deformer, GroupPin, TEXT("Reference"));
	TestEqual(TEXT("A secondary input stays in its group"), FindKernelBinding(Kernel.Path, TEXT("Reference")).Group, GroupName);

	const FString RenamedGroup = Subsystem->RenameKernelInputGroup(Deformer, Kernel.Path, GroupName, TEXT("Target"));
	TestEqual(TEXT("RenameKernelInputGroup returns the final name"), RenamedGroup, FString(TEXT("Target")));
	TestTrue(TEXT("The kernel lists the renamed group"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).InputGroups.Contains(RenamedGroup));
	TestEqual(TEXT("The bindings of the group follow it"), FindKernelBinding(Kernel.Path, TEXT("Reference")).Group, RenamedGroup);

	Subsystem->SetBindingDataType(Deformer, FindKernelBinding(Kernel.Path, TEXT("Reference")).PinPath, OtherType->Name);
	TestEqual(TEXT("A kernel binding gets a new data type"), FindKernelBinding(Kernel.Path, TEXT("Reference")).DataType, OtherType->Name);
	Subsystem->SetBindingDataDomain(Deformer, RenamedInput, FString());
	TestEqual(TEXT("A kernel input can become a parameter"), FindKernelBinding(Kernel.Path, TEXT("Origin")).DataDomain, FString());

	// Loop bindings
	const FDeformerGraphNodeInfo LoopEntry = Subsystem->AddNode(Deformer, Graph, TEXT("LoopTerminal/Entry"), FVector2D(0.0, 400.0));
	const FString LoopPin = Subsystem->AddLoopBinding(Deformer, LoopEntry.Path, TEXT("Carried"), PositionType, TEXT("Vertex"));
	const FString RenamedLoopPin = Subsystem->RenameBinding(Deformer, LoopPin, TEXT("Accumulated"));
	const FDeformerGraphLoopInfo LoopInfo = Subsystem->GetLoopInfo(Deformer, LoopEntry.Path);
	if (TestEqual(TEXT("The loop has one binding"), LoopInfo.Bindings.Num(), 1))
	{
		TestEqual(TEXT("A loop binding is renamed"), LoopInfo.Bindings[0].Name, FString(TEXT("Accumulated")));
		TestEqual(TEXT("RenameBinding returns the loop pin"), LoopInfo.Bindings[0].PinPath, RenamedLoopPin);
	}
	Subsystem->SetBindingDataType(Deformer, RenamedLoopPin, OtherType->Name);
	const FDeformerGraphLoopInfo RetypedLoopInfo = Subsystem->GetLoopInfo(Deformer, LoopEntry.Path);
	TestTrue(TEXT("A loop binding gets a new data type"), RetypedLoopInfo.Bindings.Num() == 1 && RetypedLoopInfo.Bindings[0].DataType == OtherType->Name);

	// Sub-graph signature, from its entry node and from the node running it
	const FDeformerGraphNodeInfo SubGraphNode = Subsystem->AddNode(Deformer, Graph, TEXT("SubGraph/Offset"), FVector2D(0.0, 800.0));
	const FString EntryPin = Subsystem->AddGraphBinding(Deformer, SubGraphNode.SubGraphPath, TEXT("Input"), TEXT("Amount"), PositionType, TEXT("Vertex"));
	const FString RenamedEntryPin = Subsystem->RenameBinding(Deformer, EntryPin, TEXT("Strength"));
	const FDeformerGraphGraphInfo SubGraphInfo = Subsystem->GetGraphInfo(Deformer, SubGraphNode.SubGraphPath);
	if (TestEqual(TEXT("The sub-graph has one binding"), SubGraphInfo.Bindings.Num(), 1))
	{
		TestEqual(TEXT("A sub-graph binding is renamed"), SubGraphInfo.Bindings[0].Name, FString(TEXT("Strength")));
		TestEqual(TEXT("RenameBinding returns the entry node pin"), SubGraphInfo.Bindings[0].PinPath, RenamedEntryPin);
	}
	const FDeformerGraphNodeInfo CallerNode = Subsystem->GetNodeInfo(Deformer, SubGraphNode.Path);
	const FDeformerGraphPinInfo* CallerPin = FindPin(CallerNode, TEXT("Strength"), TEXT("Input"));
	if (TestNotNull(TEXT("The node running the sub-graph follows the rename"), CallerPin))
	{
		Subsystem->SetBindingDataDomain(Deformer, CallerPin->Path, FString());
		const FDeformerGraphGraphInfo RedomainedInfo = Subsystem->GetGraphInfo(Deformer, SubGraphNode.SubGraphPath);
		TestTrue(TEXT("A sub-graph input can become a parameter, from the node running it"), RedomainedInfo.Bindings.Num() == 1 && RedomainedInfo.Bindings[0].DataDomain.IsEmpty());
	}

	// Raise paths
	AddExpectedErrorPlain(TEXT("[NotFound:PinPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameBinding(Deformer, Kernel.Path + TEXT(".NoSuchPin"), TEXT("Other"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameBinding(Deformer, ReadPosition->Path, TEXT("Other"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"), EAutomationExpectedErrorFlags::Contains, 2);
	Subsystem->RenameBinding(Deformer, RenamedInput, TEXT("Not Valid"));
	Subsystem->RenameKernelInputGroup(Deformer, Kernel.Path, RenamedGroup, TEXT("Not Valid"));
	TestEqual(TEXT("A refused rename keeps the name"), FindKernelBinding(Kernel.Path, TEXT("Origin")).PinPath, RenamedInput);

	AddExpectedErrorPlain(TEXT("[NotFound:DataType]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetBindingDataType(Deformer, RenamedOutput, TEXT("NoSuchType"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain]"), EAutomationExpectedErrorFlags::Contains, 3);
	Subsystem->SetBindingDataDomain(Deformer, RenamedOutput, TEXT("NotADomain"));
	Subsystem->SetBindingDataDomain(Deformer, RenamedOutput, FString());
	Subsystem->SetBindingDataDomain(Deformer, RenamedLoopPin, FString());
	TestEqual(TEXT("A kernel output keeps its data domain"), FindKernelBinding(Kernel.Path, TEXT("Result")).DataDomain, FString(TEXT("Vertex")));

	AddExpectedErrorPlain(TEXT("[NotFound:GroupName]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameKernelInputGroup(Deformer, Kernel.Path, TEXT("NoSuchGroup"), TEXT("Other"));

	// Function graphs are read-only, so is their signature.
	constexpr bool bIsPublic = false;
	Subsystem->ConvertSubGraphToFunction(Deformer, SubGraphNode.Path, TEXT("ApplyOffset"), TEXT("Tests"), bIsPublic);
	const FDeformerGraphGraphInfo FunctionInfo = Subsystem->GetGraphInfo(Deformer, TEXT("ApplyOffset"));
	if (TestEqual(TEXT("The function keeps the binding"), FunctionInfo.Bindings.Num(), 1))
	{
		AddExpectedErrorPlain(TEXT("[ReadOnly:GraphPath]"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->RenameBinding(Deformer, FunctionInfo.Bindings[0].PinPath, TEXT("Other"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingToolsetTest, "Plugins.DeformerGraph.Scripting.Toolset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingToolsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::Tests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// The toolset registry asks the class default object, which must hand tool calls to the live subsystem.
	const IToolsetProvider* Provider = GetDefault<UDeformerGraphScriptingSubsystem>();
	TestTrue(TEXT("Tools dispatch on an instance"), Provider->UsesInstanceDispatch());
	TestEqual(TEXT("Tools dispatch on the live subsystem"), Provider->ResolveToolDispatchTarget(), static_cast<UObject*>(Subsystem));

	int32 NumPythonCallable = 0;
	for (TFieldIterator<UFunction> It(UDeformerGraphScriptingSubsystem::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		const UFunction* Function = *It;
		if (Function->HasMetaData(TEXT("PythonCallable")))
		{
			++NumPythonCallable;
			TestTrue(FString::Printf(TEXT("%s is an MCP tool with an access mode"), *Function->GetName()),
				Function->HasMetaData(TEXT("AICallable")) && Function->HasMetaData(TEXT("AIAccessMode")));
		}
	}
	TestTrue(TEXT("The subsystem has PythonCallable functions"), NumPythonCallable > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
