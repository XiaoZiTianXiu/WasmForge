// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetData.h"
#include "DeformerGraphScriptingSubsystem.h"
#include "DeformerGraphScriptingTestDataInterface.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Engine/SkeletalMesh.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "OptimusComponentSource.h"
#include "OptimusComputeDataInterface.h"
#include "OptimusDeformer.h"
#include "OptimusNodeGraph.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#include <limits>

// One test per area of UDeformerGraphScriptingSubsystem: the success path of each function, then each error it raises.
// The errors of the shared helpers (path resolution, names, data types and domains) are covered once, in the area that
// uses them most.
namespace UE::OptimusScripting::CoverageTests
{
	static const FName PermissionOwner(TEXT("DeformerGraphScriptingCoverageTests"));
	static const FString UpdateGraph(TEXT("UpdateGraph"));

	UDeformerGraphScriptingSubsystem* GetScriptingSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UDeformerGraphScriptingSubsystem>() : nullptr;
	}

	UOptimusDeformer* NewTransientDeformer()
	{
		UOptimusDeformer* Deformer = NewObject<UOptimusDeformer>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		// The asset factory adds the primary binding; data interface nodes read from it.
		Deformer->AddComponentBinding(nullptr, UOptimusComponentSourceBinding::GetPrimaryBindingName());
		return Deformer;
	}

	FString GetPrimaryBindingName()
	{
		return UOptimusComponentSourceBinding::GetPrimaryBindingName().ToString();
	}

	/** The float type if it matches Predicate, as its values and links are the simplest, otherwise the first type that does. */
	const FDeformerGraphDataTypeInfo* FindDataType(const TArray<FDeformerGraphDataTypeInfo>& DataTypes, TFunctionRef<bool(const FDeformerGraphDataTypeInfo&)> Predicate)
	{
		const FDeformerGraphDataTypeInfo* Float = DataTypes.FindByPredicate([&Predicate](const FDeformerGraphDataTypeInfo& DataType)
		{
			return DataType.Name.Equals(TEXT("float"), ESearchCase::IgnoreCase) && Predicate(DataType);
		});
		return Float ? Float : DataTypes.FindByPredicate(Predicate);
	}

	const FDeformerGraphDataTypeInfo* FindNamedDataType(const TArray<FDeformerGraphDataTypeInfo>& DataTypes, const TCHAR* Name, TFunctionRef<bool(const FDeformerGraphDataTypeInfo&)> Predicate)
	{
		return DataTypes.FindByPredicate([Name, &Predicate](const FDeformerGraphDataTypeInfo& DataType)
		{
			return DataType.Name.Equals(Name, ESearchCase::IgnoreCase) && Predicate(DataType);
		});
	}

	const FDeformerGraphPinInfo* FindPinByName(const FDeformerGraphNodeInfo& Node, const FString& PinName)
	{
		return Node.Pins.FindByPredicate([&PinName](const FDeformerGraphPinInfo& Pin)
		{
			return Pin.Name == PinName;
		});
	}

	const FDeformerGraphPinInfo* FindPinByPath(const FDeformerGraphNodeInfo& Node, const FString& PinPath)
	{
		return Node.Pins.FindByPredicate([&PinPath](const FDeformerGraphPinInfo& Pin)
		{
			return Pin.Path == PinPath;
		});
	}

	const FDeformerGraphSettingInfo* FindSetting(const FDeformerGraphNodeInfo& Node, const FString& SettingName)
	{
		return Node.Settings.FindByPredicate([&SettingName](const FDeformerGraphSettingInfo& Setting)
		{
			return Setting.Name == SettingName;
		});
	}

	const FDeformerGraphBindingInfo* FindBinding(const TArray<FDeformerGraphBindingInfo>& Bindings, const FString& BindingName)
	{
		return Bindings.FindByPredicate([&BindingName](const FDeformerGraphBindingInfo& Binding)
		{
			return Binding.Name == BindingName;
		});
	}

	const FDeformerGraphVariableInfo* FindVariable(const FDeformerGraphInfo& Info, const FString& VariableName)
	{
		return Info.Variables.FindByPredicate([&VariableName](const FDeformerGraphVariableInfo& Variable)
		{
			return Variable.Name == VariableName;
		});
	}

	const FDeformerGraphResourceInfo* FindResource(const FDeformerGraphInfo& Info, const FString& ResourceName)
	{
		return Info.Resources.FindByPredicate([&ResourceName](const FDeformerGraphResourceInfo& Resource)
		{
			return Resource.Name == ResourceName;
		});
	}

	const FDeformerGraphComponentBindingInfo* FindComponentBinding(const FDeformerGraphInfo& Info, const FString& BindingName)
	{
		return Info.ComponentBindings.FindByPredicate([&BindingName](const FDeformerGraphComponentBindingInfo& Binding)
		{
			return Binding.Name == BindingName;
		});
	}

	int32 GetNumNodes(UDeformerGraphScriptingSubsystem* Subsystem, UOptimusDeformer* Deformer, const FString& GraphPath)
	{
		return Subsystem->GetGraphInfo(Deformer, GraphPath).Nodes.Num();
	}

	/** Same filter as the subsystem's: editable, and neither read-only, transient nor deprecated. */
	bool IsEditableSetting(const FProperty& Property)
	{
		return Property.HasAnyPropertyFlags(CPF_Edit) && !Property.HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_EditConst);
	}

	/** Refuses every reference, as a UEFN project refuses e.g. free content referencing paid content. */
	class FRefuseEveryReferenceFilter : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = INVTEXT("Refused by the coverage test filter.");
			}
			return false;
		}
	};

	/** Makes the editor refuse every asset reference while in scope, then restores the filter a project may have registered. */
	class FScopedRefuseEveryReference
	{
	public:
		FScopedRefuseEveryReference()
			: PreviousFilter(GEditor->OnMakeAssetReferenceFilter())
		{
			GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
			{
				return MakeShared<FRefuseEveryReferenceFilter>();
			});
		}

		~FScopedRefuseEveryReference()
		{
			GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
		}

	private:
		UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageValidationTest, "Plugins.DeformerGraph.Scripting.Coverage.Validation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* VariableType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBeVariable; });
	if (!TestNotNull(TEXT("A data type is usable for variables"), VariableType))
	{
		return false;
	}

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Deformer] Deformer is null."), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetDeformerInfo(nullptr);

	// The permission lists only apply to assets, so this part works on a real one, deleted at the end.
	const FString Folder = FString::Printf(TEXT("/Game/DGScriptingCoverage_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString AssetPath = Folder / TEXT("DG_Coverage");
	UOptimusDeformer* Asset = Subsystem->CreateDeformer(AssetPath);
	if (!TestNotNull(TEXT("CreateDeformer creates the asset"), Asset))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		if (UEditorAssetSubsystem* EditorAssets = GEditor->GetEditorSubsystem<UEditorAssetSubsystem>())
		{
			EditorAssets->DeleteLoadedAsset(Asset);
		}
	};
	TestTrue(TEXT("The new deformer is an asset"), Asset->IsAsset());
	TestFalse(TEXT("GetDeformerInfo reads the new asset"), Subsystem->GetDeformerInfo(Asset).AssetPath.IsEmpty());

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Invalid asset path 'NotAPath'"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("An invalid path creates nothing"), Subsystem->CreateDeformer(TEXT("NotAPath")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] An asset already exists"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("An existing path creates nothing"), Subsystem->CreateDeformer(AssetPath));

	IAssetTools& AssetTools = IAssetTools::Get();
	ON_SCOPE_EXIT
	{
		AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
		AssetTools.UnregisterIsObjectPathAllowedDelegate(PermissionOwner);
	};

	// A read-only folder can be read, not edited or created in.
	AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(Folder));
	TestFalse(TEXT("A read-only deformer can be read"), Subsystem->GetDeformerInfo(Asset).AssetPath.IsEmpty());
	AddExpectedErrorPlain(TEXT("[ReadOnly:Deformer]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddVariable(Asset, TEXT("Blocked"), VariableType->Name, FString());
	TestEqual(TEXT("A read-only deformer is not edited"), Subsystem->GetDeformerInfo(Asset).Variables.Num(), 0);
	AddExpectedErrorPlain(TEXT("[ReadOnly:AssetPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("Nothing is created in a read-only folder"), Subsystem->CreateDeformer(Folder / TEXT("DG_ReadOnly")));
	AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);

	// A hidden folder, or a path the editor does not allow, is reported as not found: one error for each GetDeformerInfo(Asset) below.
	AddExpectedErrorPlain(TEXT("[NotFound:Deformer]"), EAutomationExpectedErrorFlags::Contains, 2);
	AssetTools.GetFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(Folder));
	Subsystem->GetDeformerInfo(Asset);
	AddExpectedErrorPlain(TEXT("[NotFound:AssetPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("Nothing is created in a hidden folder"), Subsystem->CreateDeformer(Folder / TEXT("DG_Hidden")));
	AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);

	AssetTools.RegisterIsObjectPathAllowedDelegate(PermissionOwner, FIsObjectPathAllowed::CreateLambda([Folder](const FString& ObjectPath, FText* OutErrorMessage)
	{
		return !ObjectPath.StartsWith(Folder);
	}));
	Subsystem->GetDeformerInfo(Asset);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Asset path"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("Nothing is created at a path the editor does not allow"), Subsystem->CreateDeformer(Folder / TEXT("DG_NotAllowed")));
	AssetTools.UnregisterIsObjectPathAllowedDelegate(PermissionOwner);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageDeformerTest, "Plugins.DeformerGraph.Scripting.Coverage.DeformerAndPreviewMesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageDeformerTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();

	const FDeformerGraphInfo Info = Subsystem->GetDeformerInfo(Deformer);
	TestTrue(TEXT("GetDeformerInfo lists the update graph"), Info.Graphs.ContainsByPredicate([](const FDeformerGraphGraphSummary& Graph)
	{
		return Graph.Path == UpdateGraph;
	}));
	const FDeformerGraphComponentBindingInfo* Primary = FindComponentBinding(Info, GetPrimaryBindingName());
	TestTrue(TEXT("GetDeformerInfo lists the primary binding"), Primary && Primary->bIsPrimary);
	TestTrue(TEXT("ListNodeTypes filters the node types"), !Subsystem->ListNodeTypes(Deformer, TEXT("DataInterface/")).IsEmpty());
	TestTrue(TEXT("ListDataTypes lists the data types"), !Subsystem->ListDataTypes().IsEmpty());
	const TArray<FDeformerGraphComponentSourceInfo> Sources = Subsystem->ListComponentSources();
	TestTrue(TEXT("ListComponentSources lists sources with their execution domains"), Sources.ContainsByPredicate([](const FDeformerGraphComponentSourceInfo& Source)
	{
		return !Source.ExecutionDomains.IsEmpty();
	}));

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Test mesh"), Mesh))
	{
		return false;
	}
	Subsystem->SetPreviewMesh(Deformer, Mesh);
	TestEqual(TEXT("SetPreviewMesh sets the mesh"), Deformer->GetPreviewMesh(), Mesh);
	TestFalse(TEXT("GetDeformerInfo reports the preview mesh"), Subsystem->GetDeformerInfo(Deformer).PreviewMesh.IsEmpty());
	Subsystem->SetPreviewMesh(Deformer, nullptr);
	TestNull(TEXT("SetPreviewMesh clears the mesh"), Deformer->GetPreviewMesh());

	{
		IAssetTools& AssetTools = IAssetTools::Get();
		AssetTools.GetFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(TEXT("/Engine/EngineMeshes")));
		ON_SCOPE_EXIT
		{
			AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		};
		AddExpectedErrorPlain(TEXT("[NotFound:PreviewMesh] Mesh"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetPreviewMesh(Deformer, Mesh);
		TestNull(TEXT("A hidden mesh is not set"), Deformer->GetPreviewMesh());
	}

	{
		const FScopedRefuseEveryReference RefuseEveryReference;
		AddExpectedErrorPlain(TEXT("[InvalidArgument:PreviewMesh] Cannot reference"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetPreviewMesh(Deformer, Mesh);
		TestNull(TEXT("A refused mesh is not set"), Deformer->GetPreviewMesh());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageGraphsTest, "Plugins.DeformerGraph.Scripting.Coverage.Graphs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageGraphsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();

	const FString Pulse = Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Pulse"));
	TestEqual(TEXT("AddGraph adds a trigger graph"), Pulse, FString(TEXT("Pulse")));
	TestEqual(TEXT("GetGraphInfo reads its type"), Subsystem->GetGraphInfo(Deformer, Pulse).GraphType, FString(TEXT("Trigger")));
	TestFalse(TEXT("AddGraph adds a setup graph"), Subsystem->AddGraph(Deformer, TEXT("Setup"), FString()).IsEmpty());
	const FString Wave = Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Wave"));
	const int32 NumGraphs = Subsystem->GetDeformerInfo(Deformer).Graphs.Num();

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphType] GraphType must be"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddGraph(Deformer, TEXT("Sideways"), TEXT("Sideways"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphType] The deformer already has a setup graph"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddGraph(Deformer, TEXT("Setup"), FString());
	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphName] Invalid graph name 'Bad.Name'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Bad.Name"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphName] A graph named 'Pulse' already exists"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Pulse"));
	TestEqual(TEXT("A failed AddGraph adds nothing"), Subsystem->GetDeformerInfo(Deformer).Graphs.Num(), NumGraphs);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphPath] The Update graph 'UpdateGraph' cannot be renamed"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameGraph(Deformer, UpdateGraph, TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName] Invalid graph name 'Bad.Name'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameGraph(Deformer, Pulse, TEXT("Bad.Name"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName] A graph named 'Wave' already exists"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameGraph(Deformer, Pulse, Wave);

	const FString Beat = Subsystem->RenameGraph(Deformer, Pulse, TEXT("Beat"));
	TestEqual(TEXT("RenameGraph renames the trigger graph"), Beat, FString(TEXT("Beat")));
	Subsystem->RemoveGraph(Deformer, Beat);
	TestEqual(TEXT("RemoveGraph removes the trigger graph"), Subsystem->GetDeformerInfo(Deformer).Graphs.Num(), NumGraphs - 1);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphPath] The update graph cannot be removed"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveGraph(Deformer, UpdateGraph);
	AddExpectedErrorPlain(TEXT("[NotFound:GraphPath] No graph 'NoSuchGraph'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetGraphInfo(Deformer, TEXT("NoSuchGraph"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageNodesTest, "Plugins.DeformerGraph.Scripting.Coverage.Nodes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageNodesTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* VariableType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBeVariable; });
	const FDeformerGraphDataTypeInfo* ResourceType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBeResource; });
	const TArray<FDeformerGraphNodeTypeInfo> ConstantTypes = Subsystem->ListNodeTypes(Deformer, TEXT("Constant/"));
	if (!TestNotNull(TEXT("A data type is usable for variables"), VariableType) ||
		!TestNotNull(TEXT("A data type is usable for resources"), ResourceType) ||
		!TestFalse(TEXT("Constant node types are listed"), ConstantTypes.IsEmpty()))
	{
		return false;
	}
	Subsystem->AddVariable(Deformer, TEXT("Strength"), VariableType->Name, FString());
	Subsystem->AddResource(Deformer, TEXT("Buffer"), ResourceType->Name, FString());

	// Every kind of node, each read back with the node type that created it.
	const TArray<FString> NodeTypes = {
		TEXT("Node/OptimusNode_CustomComputeKernel"),
		TEXT("DataInterface/OptimusSkinnedMeshDataInterface"),
		ConstantTypes[0].NodeType,
		TEXT("Variable/Strength"),
		TEXT("Resource/Buffer"),
		TEXT("ResourceGet/Buffer"),
		TEXT("ResourceSet/Buffer"),
		TEXT("ComponentBinding/") + GetPrimaryBindingName(),
		TEXT("SubGraph/Inner"),
		TEXT("LoopTerminal/Entry"),
	};
	TArray<FDeformerGraphNodeInfo> Nodes;
	for (int32 Index = 0; Index < NodeTypes.Num(); ++Index)
	{
		const FDeformerGraphNodeInfo& Node = Nodes.Add_GetRef(Subsystem->AddNode(Deformer, UpdateGraph, NodeTypes[Index], FVector2D(100.0 + Index * 300.0, 100.0)));
		TestEqual(FString::Printf(TEXT("AddNode adds a '%s' node"), *NodeTypes[Index]), Node.NodeType, NodeTypes[Index]);
	}
	const FDeformerGraphNodeInfo& Kernel = Nodes[0];
	const FDeformerGraphNodeInfo& Constant = Nodes[2];
	TestEqual(TEXT("GetNodeInfo reads a node"), Subsystem->GetNodeInfo(Deformer, Kernel.Path).NodeType, Kernel.NodeType);

	Subsystem->SetNodePosition(Deformer, Kernel.Path, FVector2D(500.0, 600.0));
	TestTrue(TEXT("SetNodePosition moves the node"), Subsystem->GetNodeInfo(Deformer, Kernel.Path).Position.Equals(FVector2D(500.0, 600.0)));

	// A pin with a value, then a value its type does not accept.
	if (const FDeformerGraphPinInfo* ValuePin = Constant.Pins.FindByPredicate([](const FDeformerGraphPinInfo& Pin) { return Pin.bHasValue; }))
	{
		Subsystem->SetPinValue(Deformer, ValuePin->Path, ValuePin->Value);
		const FDeformerGraphNodeInfo ConstantInfo = Subsystem->GetNodeInfo(Deformer, Constant.Path);
		const FDeformerGraphPinInfo* UpdatedPin = FindPinByPath(ConstantInfo, ValuePin->Path);
		TestTrue(TEXT("SetPinValue keeps a valid value"), UpdatedPin && UpdatedPin->Value == ValuePin->Value);
	}
	const bool bHasBoolConstant = Subsystem->ListNodeTypes(Deformer, TEXT("Constant/BoolProperty")).ContainsByPredicate([](const FDeformerGraphNodeTypeInfo& NodeType)
	{
		return NodeType.NodeType.Equals(TEXT("Constant/BoolProperty"), ESearchCase::IgnoreCase);
	});
	if (bHasBoolConstant)
	{
		const FDeformerGraphNodeInfo BoolConstant = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Constant/BoolProperty"), FVector2D(100.0, 400.0));
		if (const FDeformerGraphPinInfo* BoolPin = BoolConstant.Pins.FindByPredicate([](const FDeformerGraphPinInfo& Pin) { return Pin.bHasValue; }))
		{
			Subsystem->SetPinValue(Deformer, BoolPin->Path, TEXT("True"));
			const FDeformerGraphNodeInfo BoolConstantInfo = Subsystem->GetNodeInfo(Deformer, BoolConstant.Path);
			const FDeformerGraphPinInfo* UpdatedBoolPin = FindPinByPath(BoolConstantInfo, BoolPin->Path);
			TestTrue(TEXT("SetPinValue sets the value"), UpdatedBoolPin && UpdatedBoolPin->Value == TEXT("True"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] 'maybe' is not a valid value for pin"), EAutomationExpectedErrorFlags::Contains, 1);
			Subsystem->SetPinValue(Deformer, BoolPin->Path, TEXT("maybe"));
		}
	}
	else
	{
		AddInfo(TEXT("No bool constant node type: the invalid pin value error is not covered."));
	}

	Subsystem->RemoveNodes(Deformer, { Constant.Path });
	const int32 NumNodes = GetNumNodes(Subsystem, Deformer, UpdateGraph);
	TestFalse(TEXT("RemoveNodes removes the node"), Subsystem->GetGraphInfo(Deformer, UpdateGraph).Nodes.ContainsByPredicate([&Constant](const FDeformerGraphNodeInfo& Node)
	{
		return Node.Path == Constant.Path;
	}));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] 'NoSlash' is not a node type"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("NoSlash"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] Unknown node class 'NoSuchClass'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Node/NoSuchClass"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] Unknown data interface 'NoSuchInterface'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("DataInterface/NoSuchInterface"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] Unknown data type 'NoSuchType'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Constant/NoSuchType"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] No variable 'NoSuchVariable'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Variable/NoSuchVariable"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] No resource 'NoSuchResource'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("ResourceGet/NoSuchResource"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] No component binding 'NoSuchBinding'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("ComponentBinding/NoSuchBinding"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] Invalid sub-graph name 'Bad.Name'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("SubGraph/Bad.Name"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] 'GraphTerminal/Entry' nodes are created with their graph or loop"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("GraphTerminal/Entry"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] Unknown node kind 'Sideways'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Sideways/Node"), FVector2D(100.0, 700.0));
	TestEqual(TEXT("A failed AddNode adds nothing"), GetNumNodes(Subsystem, Deformer, UpdateGraph), NumNodes);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodePath] 'NoSlash' is not a node path"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetNodeInfo(Deformer, TEXT("NoSlash"));
	AddExpectedErrorPlain(TEXT("[NotFound:NodePath] No graph 'NoSuchGraph' in node path"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetNodeInfo(Deformer, TEXT("NoSuchGraph/Node"));
	AddExpectedErrorPlain(TEXT("[NotFound:NodePath] No node 'NoSuchNode'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetNodeInfo(Deformer, TEXT("UpdateGraph/NoSuchNode"));
	AddExpectedErrorPlain(TEXT("[NotFound:NodePaths] No node 'Ghost'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveNodes(Deformer, { TEXT("UpdateGraph/Ghost") });

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Position]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetNodePosition(Deformer, Kernel.Path, FVector2D(std::numeric_limits<double>::quiet_NaN(), 0.0));
	TestTrue(TEXT("An invalid position does not move the node"), Subsystem->GetNodeInfo(Deformer, Kernel.Path).Position.Equals(FVector2D(500.0, 600.0)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageLinksTest, "Plugins.DeformerGraph.Scripting.Coverage.Links", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageLinksTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBePin; });
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}
	const FString PinTypeShader = PinType->ShaderType;
	const FDeformerGraphDataTypeInfo* OtherPinType = DataTypes.FindByPredicate([&PinTypeShader](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBePin && !DataType.ShaderType.IsEmpty() && DataType.ShaderType != PinTypeShader;
	});

	const FString Pulse = Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Pulse"));
	const FDeformerGraphNodeInfo First = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("First"), TEXT("Vertex"), FVector2D(100.0, 100.0));
	const FDeformerGraphNodeInfo Second = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Second"), TEXT("Vertex"), FVector2D(500.0, 100.0));
	const FDeformerGraphNodeInfo Elsewhere = Subsystem->AddKernel(Deformer, Pulse, TEXT("Elsewhere"), TEXT("Vertex"), FVector2D(100.0, 100.0));
	const FDeformerGraphNodeInfo Reader = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D(100.0, 400.0));
	const FString Output = Subsystem->AddKernelBinding(Deformer, First.Path, TEXT("Output"), TEXT("Out"), PinType->Name, TEXT("Vertex"));
	const FString Input = Subsystem->AddKernelBinding(Deformer, Second.Path, TEXT("Input"), TEXT("In"), PinType->Name, TEXT("Vertex"));
	const FString ElsewhereInput = Subsystem->AddKernelBinding(Deformer, Elsewhere.Path, TEXT("Input"), TEXT("In"), PinType->Name, TEXT("Vertex"));
	if (!TestFalse(TEXT("The kernels have their pins"), Output.IsEmpty() || Input.IsEmpty() || ElsewhereInput.IsEmpty()))
	{
		return false;
	}

	Subsystem->AddLink(Deformer, Output, Input);
	TestEqual(TEXT("AddLink links the pins"), Subsystem->GetGraphInfo(Deformer, UpdateGraph).Links.Num(), 1);
	const FDeformerGraphNodeInfo SecondInfo = Subsystem->GetNodeInfo(Deformer, Second.Path);
	const FDeformerGraphPinInfo* LinkedInput = FindPinByPath(SecondInfo, Input);
	TestTrue(TEXT("GetNodeInfo reports the link"), LinkedInput && LinkedInput->LinkedPinPaths.Contains(Output));
	Subsystem->RemoveLink(Deformer, Output, Input);
	TestEqual(TEXT("RemoveLink unlinks the pins"), Subsystem->GetGraphInfo(Deformer, UpdateGraph).Links.Num(), 0);
	Subsystem->AddLink(Deformer, Output, Input);
	TestEqual(TEXT("RemoveAllLinks returns the number of links removed"), Subsystem->RemoveAllLinks(Deformer, Input), 1);
	TestEqual(TEXT("RemoveAllLinks on an unlinked pin removes none"), Subsystem->RemoveAllLinks(Deformer, Input), 0);
	TestFalse(TEXT("AddLinkWithNewPin returns the new pin"), Subsystem->AddLinkWithNewPin(Deformer, Output, Second.Path).IsEmpty());
	TestEqual(TEXT("AddLinkWithNewPin links the new pin"), Subsystem->GetGraphInfo(Deformer, UpdateGraph).Links.Num(), 1);

	AddExpectedErrorPlain(FString::Printf(TEXT("[InvalidArgument:OutputPinPath] Pin '%s' is not an output pin"), *Input), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLink(Deformer, Input, Output);
	AddExpectedErrorPlain(FString::Printf(TEXT("[InvalidArgument:InputPinPath] Pin '%s' is not an input pin"), *Output), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLink(Deformer, Output, Output);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:InputPinPath] Pins in different graphs cannot be linked"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLink(Deformer, Output, ElsewhereInput);
	if (OtherPinType)
	{
		const FString Mismatched = Subsystem->AddKernelBinding(Deformer, Second.Path, TEXT("Input"), TEXT("Mismatched"), OtherPinType->Name, TEXT("Vertex"));
		AddExpectedErrorPlain(TEXT("[InvalidArgument:InputPinPath] Cannot link"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->AddLink(Deformer, Output, Mismatched);
	}
	else
	{
		AddInfo(TEXT("No second pin type: the incompatible link error is not covered."));
	}
	AddExpectedErrorPlain(TEXT("[NotFound:InputPinPath] Pins"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveLink(Deformer, Output, Input);
	TestEqual(TEXT("Failed link edits leave the links as they were"), Subsystem->GetGraphInfo(Deformer, UpdateGraph).Links.Num(), 1);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:TargetNodePath] The source pin and the target node are in different graphs"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLinkWithNewPin(Deformer, Output, Elsewhere.Path);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:TargetNodePath] Node"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLinkWithNewPin(Deformer, Output, Reader.Path);

	AddExpectedErrorPlain(FString::Printf(TEXT("[InvalidArgument:PinPath] '%s' is not a pin path"), *First.Path), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveAllLinks(Deformer, First.Path);
	AddExpectedErrorPlain(TEXT("[NotFound:PinPath] No pin 'NoSuchPin'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveAllLinks(Deformer, First.Path + TEXT(".NoSuchPin"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Pin"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetPinValue(Deformer, Output, TEXT("1"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageCommentsTest, "Plugins.DeformerGraph.Scripting.Coverage.Comments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageCommentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();

	const FDeformerGraphNodeInfo Comment = Subsystem->AddComment(Deformer, UpdateGraph, TEXT("Note"), FVector2D(100.0, 100.0), FVector2D(300.0, 200.0), FLinearColor::Red);
	TestTrue(TEXT("AddComment adds a comment"), Comment.bIsComment && Comment.Comment == TEXT("Note"));
	TestTrue(TEXT("AddComment sets the size"), Comment.CommentSize.Equals(FVector2D(300.0, 200.0)));
	Subsystem->SetComment(Deformer, Comment.Path, TEXT("Updated"));
	TestEqual(TEXT("SetComment sets the text"), Subsystem->GetNodeInfo(Deformer, Comment.Path).Comment, FString(TEXT("Updated")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Size] Size must be positive"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddComment(Deformer, UpdateGraph, TEXT("Flat"), FVector2D(100.0, 400.0), FVector2D(0.0, 100.0), FLinearColor::White);
	TestEqual(TEXT("A failed AddComment adds nothing"), GetNumNodes(Subsystem, Deformer, UpdateGraph), 1);

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Kernel"), TEXT("Vertex"), FVector2D(500.0, 100.0));
	AddExpectedErrorPlain(TEXT("is not a comment"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetComment(Deformer, Kernel.Path, TEXT("Not a comment"));

	Subsystem->RemoveNodes(Deformer, { Comment.Path });
	TestEqual(TEXT("RemoveNodes removes the comment"), GetNumNodes(Subsystem, Deformer, UpdateGraph), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageVariablesTest, "Plugins.DeformerGraph.Scripting.Coverage.Variables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageVariablesTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* VariableType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBeVariable; });
	if (!TestNotNull(TEXT("A data type is usable for variables"), VariableType))
	{
		return false;
	}
	const FString VariableTypeName = VariableType->Name;
	const FDeformerGraphDataTypeInfo* OtherVariableType = DataTypes.FindByPredicate([&VariableTypeName](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBeVariable && DataType.Name != VariableTypeName;
	});
	const FDeformerGraphDataTypeInfo* BoolType = FindNamedDataType(DataTypes, TEXT("BoolProperty"), [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBeVariable; });

	TestEqual(TEXT("AddVariable adds the variable"), Subsystem->AddVariable(Deformer, TEXT("Strength"), VariableTypeName, FString()), FString(TEXT("Strength")));
	TestEqual(TEXT("RenameVariable renames it"), Subsystem->RenameVariable(Deformer, TEXT("Strength"), TEXT("Power")), FString(TEXT("Power")));
	if (OtherVariableType)
	{
		Subsystem->SetVariableDataType(Deformer, TEXT("Power"), OtherVariableType->Name);
		const FDeformerGraphInfo Info = Subsystem->GetDeformerInfo(Deformer);
		const FDeformerGraphVariableInfo* Power = FindVariable(Info, TEXT("Power"));
		TestTrue(TEXT("SetVariableDataType sets the type"), Power && Power->DataType == OtherVariableType->Name);
	}
	if (BoolType)
	{
		Subsystem->AddVariable(Deformer, TEXT("Flag"), BoolType->Name, TEXT("True"));
		Subsystem->SetVariableDefaultValue(Deformer, TEXT("Flag"), TEXT("False"));
		AddExpectedErrorPlain(TEXT("[InvalidArgument:DefaultValue] 'maybe' is not a valid value"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->AddVariable(Deformer, TEXT("Unsure"), BoolType->Name, TEXT("maybe"));
		TestNotNull(TEXT("A variable with an invalid default value is still added"), FindVariable(Subsystem->GetDeformerInfo(Deformer), TEXT("Unsure")));
		AddExpectedErrorPlain(TEXT("[InvalidArgument:DefaultValue] 'perhaps' is not a valid value"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetVariableDefaultValue(Deformer, TEXT("Flag"), TEXT("perhaps"));
	}
	else
	{
		AddInfo(TEXT("No bool variable type: the invalid default value errors are not covered."));
	}
	const int32 NumVariables = Subsystem->GetDeformerInfo(Deformer).Variables.Num();

	AddExpectedErrorPlain(TEXT("[InvalidArgument:VariableName] Invalid name 'Bad 1'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddVariable(Deformer, TEXT("Bad 1"), VariableTypeName, FString());
	AddExpectedErrorPlain(TEXT("[NotFound:DataType] Unknown data type 'NoSuchType'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddVariable(Deformer, TEXT("Untyped"), TEXT("NoSuchType"), FString());
	TestEqual(TEXT("A failed AddVariable adds nothing"), Subsystem->GetDeformerInfo(Deformer).Variables.Num(), NumVariables);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName] Invalid name 'Bad 2'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameVariable(Deformer, TEXT("Power"), TEXT("Bad 2"));
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName] No variable 'MissingRename'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameVariable(Deformer, TEXT("MissingRename"), TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName] No variable 'MissingType'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetVariableDataType(Deformer, TEXT("MissingType"), VariableTypeName);
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName] No variable 'MissingDefault'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetVariableDefaultValue(Deformer, TEXT("MissingDefault"), FString());
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName] No variable 'MissingRemove'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveVariable(Deformer, TEXT("MissingRemove"));

	Subsystem->RemoveVariable(Deformer, TEXT("Power"));
	TestNull(TEXT("RemoveVariable removes the variable"), FindVariable(Subsystem->GetDeformerInfo(Deformer), TEXT("Power")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageResourcesTest, "Plugins.DeformerGraph.Scripting.Coverage.Resources", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageResourcesTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* ResourceType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBeResource; });
	if (!TestNotNull(TEXT("A data type is usable for resources"), ResourceType))
	{
		return false;
	}
	const FString ResourceTypeName = ResourceType->Name;
	const FDeformerGraphDataTypeInfo* OtherResourceType = DataTypes.FindByPredicate([&ResourceTypeName](const FDeformerGraphDataTypeInfo& DataType)
	{
		return DataType.bCanBeResource && DataType.Name != ResourceTypeName;
	});
	const FDeformerGraphDataTypeInfo* NonResourceType = DataTypes.FindByPredicate([](const FDeformerGraphDataTypeInfo& DataType)
	{
		return !DataType.bCanBeResource;
	});

	TestEqual(TEXT("AddResource adds the resource"), Subsystem->AddResource(Deformer, TEXT("Buffer"), ResourceTypeName, TEXT("Vertex")), FString(TEXT("Buffer")));
	FDeformerGraphInfo Info = Subsystem->GetDeformerInfo(Deformer);
	const FDeformerGraphResourceInfo* Buffer = FindResource(Info, TEXT("Buffer"));
	TestTrue(TEXT("AddResource sets the data domain"), Buffer && Buffer->DataDomain == TEXT("Vertex"));
	TestEqual(TEXT("RenameResource renames it"), Subsystem->RenameResource(Deformer, TEXT("Buffer"), TEXT("Storage")), FString(TEXT("Storage")));
	if (OtherResourceType)
	{
		Subsystem->SetResourceDataType(Deformer, TEXT("Storage"), OtherResourceType->Name);
		Info = Subsystem->GetDeformerInfo(Deformer);
		const FDeformerGraphResourceInfo* Storage = FindResource(Info, TEXT("Storage"));
		TestTrue(TEXT("SetResourceDataType sets the type"), Storage && Storage->DataType == OtherResourceType->Name);
	}
	// The binding resets the data domain, so it is set first.
	Subsystem->SetResourceComponentBinding(Deformer, TEXT("Storage"), GetPrimaryBindingName());
	Subsystem->SetResourceDataDomain(Deformer, TEXT("Storage"), TEXT("Vertex x 2"));
	Info = Subsystem->GetDeformerInfo(Deformer);
	const FDeformerGraphResourceInfo* Storage = FindResource(Info, TEXT("Storage"));
	TestTrue(TEXT("SetResourceDataDomain sets the data domain"), Storage && Storage->DataDomain == TEXT("Vertex x 2"));
	TestTrue(TEXT("SetResourceComponentBinding sets the binding"), Storage && Storage->ComponentBinding == GetPrimaryBindingName());

	AddExpectedErrorPlain(TEXT("[InvalidArgument:ResourceName] Invalid name 'Bad 1'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddResource(Deformer, TEXT("Bad 1"), ResourceTypeName, FString());
	if (NonResourceType)
	{
		AddExpectedErrorPlain(TEXT("[InvalidArgument:DataType] Data type"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->AddResource(Deformer, TEXT("Unusable"), NonResourceType->Name, FString());
	}
	else
	{
		AddInfo(TEXT("Every data type is usable for resources: the unusable data type error is not covered."));
	}
	TestEqual(TEXT("A failed AddResource adds nothing"), Subsystem->GetDeformerInfo(Deformer).Resources.Num(), 1);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] The data domain expression is empty"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceDataDomain(Deformer, TEXT("Storage"), TEXT("''"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] Invalid multiplier"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceDataDomain(Deformer, TEXT("Storage"), TEXT("Vertex x 0"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] Unknown dimension 'NoSuchDimension'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceDataDomain(Deformer, TEXT("Storage"), TEXT("NoSuchDimension"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] A multiplier only applies to a one-dimensional data domain"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceDataDomain(Deformer, TEXT("Storage"), TEXT("Vertex.Vertex x 2"));
	Info = Subsystem->GetDeformerInfo(Deformer);
	Storage = FindResource(Info, TEXT("Storage"));
	TestTrue(TEXT("An invalid data domain leaves the resource as it was"), Storage && Storage->DataDomain == TEXT("Vertex x 2"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName] Invalid name 'Bad 2'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameResource(Deformer, TEXT("Storage"), TEXT("Bad 2"));
	AddExpectedErrorPlain(TEXT("[NotFound:ResourceName] No resource 'MissingRename'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameResource(Deformer, TEXT("MissingRename"), TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[NotFound:ResourceName] No resource 'MissingType'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceDataType(Deformer, TEXT("MissingType"), ResourceTypeName);
	AddExpectedErrorPlain(TEXT("[NotFound:ResourceName] No resource 'MissingDomain'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceDataDomain(Deformer, TEXT("MissingDomain"), TEXT("Vertex"));
	AddExpectedErrorPlain(TEXT("[NotFound:ResourceName] No resource 'MissingBinding'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceComponentBinding(Deformer, TEXT("MissingBinding"), GetPrimaryBindingName());
	AddExpectedErrorPlain(TEXT("[NotFound:BindingName] No component binding 'NoSuchBinding'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetResourceComponentBinding(Deformer, TEXT("Storage"), TEXT("NoSuchBinding"));
	AddExpectedErrorPlain(TEXT("[NotFound:ResourceName] No resource 'MissingRemove'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveResource(Deformer, TEXT("MissingRemove"));

	Subsystem->RemoveResource(Deformer, TEXT("Storage"));
	TestEqual(TEXT("RemoveResource removes the resource"), Subsystem->GetDeformerInfo(Deformer).Resources.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageComponentBindingsTest, "Plugins.DeformerGraph.Scripting.Coverage.ComponentBindings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageComponentBindingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphComponentSourceInfo> Sources = Subsystem->ListComponentSources();
	if (!TestFalse(TEXT("Component sources are listed"), Sources.IsEmpty()))
	{
		return false;
	}
	const FString Primary = GetPrimaryBindingName();

	TestEqual(TEXT("AddComponentBinding adds the binding"), Subsystem->AddComponentBinding(Deformer, TEXT("Extra"), Sources[0].Name), FString(TEXT("Extra")));
	FDeformerGraphInfo Info = Subsystem->GetDeformerInfo(Deformer);
	const FDeformerGraphComponentBindingInfo* Extra = FindComponentBinding(Info, TEXT("Extra"));
	TestTrue(TEXT("AddComponentBinding sets the source"), Extra && !Extra->bIsPrimary && Extra->ComponentSource == Sources[0].Name);
	TestEqual(TEXT("RenameComponentBinding renames it"), Subsystem->RenameComponentBinding(Deformer, TEXT("Extra"), TEXT("Secondary")), FString(TEXT("Secondary")));
	Subsystem->SetComponentBindingSource(Deformer, TEXT("Secondary"), Sources.Last().Name);
	Info = Subsystem->GetDeformerInfo(Deformer);
	const FDeformerGraphComponentBindingInfo* Secondary = FindComponentBinding(Info, TEXT("Secondary"));
	TestTrue(TEXT("SetComponentBindingSource sets the source"), Secondary && Secondary->ComponentSource == Sources.Last().Name);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:BindingName] The binding name is empty"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddComponentBinding(Deformer, TEXT("  "), Sources[0].Name);
	AddExpectedErrorPlain(TEXT("[NotFound:ComponentSource] Unknown component source 'NoSuchSource'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddComponentBinding(Deformer, TEXT("Unsourced"), TEXT("NoSuchSource"));
	TestEqual(TEXT("A failed AddComponentBinding adds nothing"), Subsystem->GetDeformerInfo(Deformer).ComponentBindings.Num(), 2);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName] The binding name is empty"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameComponentBinding(Deformer, TEXT("Secondary"), FString());
	AddExpectedErrorPlain(TEXT("[InvalidArgument:BindingName] The primary component binding cannot be renamed"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameComponentBinding(Deformer, Primary, TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[NotFound:BindingName] No component binding 'MissingRename'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameComponentBinding(Deformer, TEXT("MissingRename"), TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[NotFound:BindingName] No component binding 'MissingSource'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetComponentBindingSource(Deformer, TEXT("MissingSource"), Sources[0].Name);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:BindingName] The primary component binding cannot be removed"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveComponentBinding(Deformer, Primary);
	AddExpectedErrorPlain(TEXT("[NotFound:BindingName] No component binding 'MissingRemove'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveComponentBinding(Deformer, TEXT("MissingRemove"));

	Subsystem->RemoveComponentBinding(Deformer, TEXT("Secondary"));
	TestEqual(TEXT("RemoveComponentBinding removes the binding"), Subsystem->GetDeformerInfo(Deformer).ComponentBindings.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageKernelsTest, "Plugins.DeformerGraph.Scripting.Coverage.Kernels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageKernelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const FString SourcePath = TEXT("/DeformerGraph/SourceLibraries/DSL_Matrix");

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(100.0, 100.0));
	TestTrue(TEXT("AddKernel adds a kernel"), Kernel.bIsKernel);
	FDeformerGraphKernelInfo Info = Subsystem->GetKernelInfo(Deformer, Kernel.Path);
	TestTrue(TEXT("GetKernelInfo reads its settings"), Info.KernelName == TEXT("Inflate") && Info.ExecutionDomain == TEXT("Vertex"));

	Subsystem->SetKernelName(Deformer, Kernel.Path, TEXT("Deflate"));
	Subsystem->SetKernelSource(Deformer, Kernel.Path, TEXT("// Deflate"));
	Subsystem->SetKernelExecutionDomain(Deformer, Kernel.Path, TEXT("'1'"));
	Subsystem->SetKernelGroupSize(Deformer, Kernel.Path, FIntVector(32, 2, 1));
	Subsystem->SetKernelAdditionalSources(Deformer, Kernel.Path, { SourcePath });
	Info = Subsystem->GetKernelInfo(Deformer, Kernel.Path);
	TestEqual(TEXT("SetKernelName sets the name"), Info.KernelName, FString(TEXT("Deflate")));
	TestTrue(TEXT("SetKernelSource sets the source"), Info.Source.Contains(TEXT("// Deflate")));
	TestEqual(TEXT("SetKernelExecutionDomain sets an expression"), Info.ExecutionDomain, FString(TEXT("'1'")));
	TestEqual(TEXT("SetKernelGroupSize sets the group size"), Info.GroupSize, FIntVector(32, 2, 1));
	TestEqual(TEXT("SetKernelAdditionalSources sets the sources"), Info.AdditionalSources.Num(), 1);
	Subsystem->SetKernelAdditionalSources(Deformer, Kernel.Path, {});
	TestEqual(TEXT("SetKernelAdditionalSources clears the sources"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).AdditionalSources.Num(), 0);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:KernelName] Invalid name 'Bad 1'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Bad 1"), TEXT("Vertex"), FVector2D(100.0, 400.0));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:ExecutionDomain] The execution domain expression is empty"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Empty"), TEXT("''"), FVector2D(100.0, 400.0));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:ExecutionDomain] Unknown execution domain 'NoSuchDomain'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Unknown"), TEXT("NoSuchDomain"), FVector2D(100.0, 400.0));
	TestEqual(TEXT("A failed AddKernel adds nothing"), GetNumNodes(Subsystem, Deformer, UpdateGraph), 1);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:KernelName] Invalid name 'Bad 2'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetKernelName(Deformer, Kernel.Path, TEXT("Bad 2"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:GroupSize]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetKernelGroupSize(Deformer, Kernel.Path, FIntVector(0, 1, 1));
	AddExpectedErrorPlain(TEXT("[NotFound:SourcePaths]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetKernelAdditionalSources(Deformer, Kernel.Path, { TEXT("NoSuchSource") });
	{
		const FScopedRefuseEveryReference RefuseEveryReference;
		AddExpectedErrorPlain(TEXT("[InvalidArgument:SourcePaths] Cannot reference"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetKernelAdditionalSources(Deformer, Kernel.Path, { SourcePath });
	}
	Info = Subsystem->GetKernelInfo(Deformer, Kernel.Path);
	TestTrue(TEXT("Failed kernel edits leave the kernel as it was"), Info.KernelName == TEXT("Deflate") && Info.GroupSize == FIntVector(32, 2, 1) && Info.AdditionalSources.IsEmpty());

	const FDeformerGraphNodeInfo Reader = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D(500.0, 100.0));
	AddExpectedErrorPlain(TEXT("is not a custom compute kernel"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetKernelInfo(Deformer, Reader.Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageKernelBindingsTest, "Plugins.DeformerGraph.Scripting.Coverage.KernelBindings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageKernelBindingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBePin; });
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}
	const FString PinTypeName = PinType->Name;
	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(100.0, 100.0));

	TestFalse(TEXT("AddKernelBinding adds an input"), Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Position"), PinTypeName, TEXT("Vertex")).IsEmpty());
	TestFalse(TEXT("AddKernelBinding adds an output"), Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Output"), TEXT("OutPosition"), PinTypeName, TEXT("Vertex")).IsEmpty());
	TestFalse(TEXT("AddKernelBinding adds a parameter"), Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Scale"), PinTypeName, FString()).IsEmpty());
	TestEqual(TEXT("GetKernelInfo lists the bindings"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).Bindings.Num(), 3);

	Subsystem->SetKernelBindingOptions(Deformer, Kernel.Path, TEXT("OutPosition"), false, true);
	const FDeformerGraphKernelInfo Info = Subsystem->GetKernelInfo(Deformer, Kernel.Path);
	const FDeformerGraphBindingInfo* OutPosition = FindBinding(Info.Bindings, TEXT("OutPosition"));
	TestTrue(TEXT("SetKernelBindingOptions sets the options"), OutPosition && OutPosition->bSupportRead);
	Subsystem->RemoveKernelBinding(Deformer, Kernel.Path, TEXT("Scale"));
	TestEqual(TEXT("RemoveKernelBinding removes the binding"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).Bindings.Num(), 2);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Direction] Direction must be"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Sideways"), TEXT("Sideways"), PinTypeName, TEXT("Vertex"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:BindingName] Invalid name 'Bad 1'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Bad 1"), PinTypeName, TEXT("Vertex"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] Output bindings need a data domain"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Output"), TEXT("OutScale"), PinTypeName, FString());
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Group] Only input bindings belong to a group"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Output"), TEXT("OutGrouped"), PinTypeName, TEXT("Vertex"), TEXT("Source"));
	AddExpectedErrorPlain(TEXT("[NotFound:Group] Kernel"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Grouped"), PinTypeName, TEXT("Vertex"), TEXT("NoSuchGroup"));
	TestEqual(TEXT("A failed AddKernelBinding adds nothing"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).Bindings.Num(), 2);

	AddExpectedErrorPlain(TEXT("has no binding 'MissingRemove'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveKernelBinding(Deformer, Kernel.Path, TEXT("MissingRemove"));
	AddExpectedErrorPlain(TEXT("has no output binding 'Position'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetKernelBindingOptions(Deformer, Kernel.Path, TEXT("Position"), true, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageKernelInputGroupsTest, "Plugins.DeformerGraph.Scripting.Coverage.KernelInputGroups", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageKernelInputGroupsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBePin; });
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}
	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(100.0, 100.0));

	TestEqual(TEXT("AddKernelInputGroup adds the group"), Subsystem->AddKernelInputGroup(Deformer, Kernel.Path, TEXT("Source")), FString(TEXT("Source")));
	TestTrue(TEXT("GetKernelInfo lists the group"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).InputGroups.Contains(TEXT("Source")));
	Subsystem->AddKernelBinding(Deformer, Kernel.Path, TEXT("Input"), TEXT("Position"), PinType->Name, TEXT("Vertex"), TEXT("Source"));
	const FDeformerGraphKernelInfo Info = Subsystem->GetKernelInfo(Deformer, Kernel.Path);
	const FDeformerGraphBindingInfo* Position = FindBinding(Info.Bindings, TEXT("Position"));
	TestTrue(TEXT("AddKernelBinding adds an input to the group"), Position && Position->Group == TEXT("Source") && !Position->PinPath.IsEmpty());

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GroupName] Invalid name 'Bad 1'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddKernelInputGroup(Deformer, Kernel.Path, TEXT("Bad 1"));
	AddExpectedErrorPlain(TEXT("[NotFound:GroupName] Kernel"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveKernelInputGroup(Deformer, Kernel.Path, TEXT("MissingGroup"));
	TestEqual(TEXT("Failed group edits leave the groups as they were"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).InputGroups.Num(), 1);

	Subsystem->RemoveKernelInputGroup(Deformer, Kernel.Path, TEXT("Source"));
	TestEqual(TEXT("RemoveKernelInputGroup removes the group"), Subsystem->GetKernelInfo(Deformer, Kernel.Path).InputGroups.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageLoopsTest, "Plugins.DeformerGraph.Scripting.Coverage.Loops", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageLoopsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBePin; });
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}

	const FDeformerGraphNodeInfo Entry = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("LoopTerminal/Entry"), FVector2D(100.0, 100.0));
	TestFalse(TEXT("AddNode adds the loop's return node too"), Entry.PairedNodePath.IsEmpty());
	FDeformerGraphLoopInfo Loop = Subsystem->GetLoopInfo(Deformer, Entry.Path);
	TestTrue(TEXT("GetLoopInfo reads the loop"), Loop.EntryNodePath == Entry.Path && Loop.ReturnNodePath == Entry.PairedNodePath && Loop.Count == 1);
	TestEqual(TEXT("GetLoopInfo reads the loop from its return node"), Subsystem->GetLoopInfo(Deformer, Entry.PairedNodePath).EntryNodePath, Entry.Path);

	Subsystem->SetLoopCount(Deformer, Entry.Path, 4);
	TestFalse(TEXT("AddLoopBinding returns the new pin"), Subsystem->AddLoopBinding(Deformer, Entry.Path, TEXT("Carry"), PinType->Name, TEXT("Vertex")).IsEmpty());
	Loop = Subsystem->GetLoopInfo(Deformer, Entry.Path);
	TestEqual(TEXT("SetLoopCount sets the count"), Loop.Count, 4);
	TestNotNull(TEXT("GetLoopInfo lists the binding"), FindBinding(Loop.Bindings, TEXT("Carry")));

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(500.0, 100.0));
	AddExpectedErrorPlain(TEXT("is not a loop entry or return node"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetLoopInfo(Deformer, Kernel.Path);

	// A loop carries a value per element, so it refuses a single value such as the output of a constant.
	const FDeformerGraphNodeInfo Constant = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Constant/FloatProperty"), FVector2D(100.0, 400.0));
	const FDeformerGraphPinInfo* ConstantOutput = Constant.Pins.FindByPredicate([](const FDeformerGraphPinInfo& Pin)
	{
		return Pin.Direction == TEXT("Output");
	});
	if (TestNotNull(TEXT("A float constant has an output"), ConstantOutput))
	{
		AddExpectedErrorPlain(TEXT("[InvalidArgument:SourcePinPath] Cannot add a pin for"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->AddLinkWithNewPin(Deformer, ConstantOutput->Path, Entry.Path);
		TestEqual(TEXT("A refused new pin adds no binding"), Subsystem->GetLoopInfo(Deformer, Entry.Path).Bindings.Num(), 1);
	}
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Count]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetLoopCount(Deformer, Entry.Path, 0);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:BindingName] Invalid name 'Bad 1'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLoopBinding(Deformer, Entry.Path, TEXT("Bad 1"), PinType->Name, TEXT("Vertex"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] Loop bindings need a data domain"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddLoopBinding(Deformer, Entry.Path, TEXT("Parameter"), PinType->Name, FString());
	AddExpectedErrorPlain(TEXT("[NotFound:BindingName] The loop has no binding 'MissingRemove'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveLoopBinding(Deformer, Entry.Path, TEXT("MissingRemove"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] 'LoopTerminal/Return' nodes are created with their graph or loop"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("LoopTerminal/Return"), FVector2D(100.0, 400.0));
	Loop = Subsystem->GetLoopInfo(Deformer, Entry.Path);
	TestTrue(TEXT("Failed loop edits leave the loop as it was"), Loop.Count == 4 && Loop.Bindings.Num() == 1);

	Subsystem->RemoveLoopBinding(Deformer, Entry.Path, TEXT("Carry"));
	TestEqual(TEXT("RemoveLoopBinding removes the binding"), Subsystem->GetLoopInfo(Deformer, Entry.Path).Bindings.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageSubGraphsTest, "Plugins.DeformerGraph.Scripting.Coverage.SubGraphsAndFunctions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageSubGraphsTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();
	const TArray<FDeformerGraphDataTypeInfo> DataTypes = Subsystem->ListDataTypes();
	const FDeformerGraphDataTypeInfo* PinType = FindDataType(DataTypes, [](const FDeformerGraphDataTypeInfo& DataType) { return DataType.bCanBePin; });
	if (!TestNotNull(TEXT("A data type is usable for pins"), PinType))
	{
		return false;
	}
	const FString PinTypeName = PinType->Name;
	Subsystem->AddGraph(Deformer, TEXT("Trigger"), TEXT("Pulse"));

	const FDeformerGraphNodeInfo SubGraphNode = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("SubGraph/Offset"), FVector2D(100.0, 100.0));
	const FString SubGraph = SubGraphNode.SubGraphPath;
	TestFalse(TEXT("AddGraphBinding adds an input"), Subsystem->AddGraphBinding(Deformer, SubGraph, TEXT("Input"), TEXT("Amount"), PinTypeName, FString()).IsEmpty());
	TestFalse(TEXT("AddGraphBinding adds an output"), Subsystem->AddGraphBinding(Deformer, SubGraph, TEXT("Output"), TEXT("Result"), PinTypeName, TEXT("Vertex")).IsEmpty());
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataDomain] Sub-graph outputs need a data domain"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddGraphBinding(Deformer, SubGraph, TEXT("Output"), TEXT("Parameter"), PinTypeName, FString());
	TestEqual(TEXT("GetGraphInfo lists the signature"), Subsystem->GetGraphInfo(Deformer, SubGraph).Bindings.Num(), 2);
	Subsystem->RemoveGraphBinding(Deformer, SubGraph, TEXT("Result"));
	TestEqual(TEXT("RemoveGraphBinding removes the binding"), Subsystem->GetGraphInfo(Deformer, SubGraph).Bindings.Num(), 1);

	AddExpectedErrorPlain(TEXT("is not a function graph or a sub-graph"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddGraphBinding(Deformer, UpdateGraph, TEXT("Input"), TEXT("Amount"), PinTypeName, FString());
	AddExpectedErrorPlain(TEXT("has no binding 'MissingRemove'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveGraphBinding(Deformer, SubGraph, TEXT("MissingRemove"));

	const FDeformerGraphGraphInfo SubGraphInfo = Subsystem->GetGraphInfo(Deformer, SubGraph);
	const FDeformerGraphNodeInfo* EntryNode = SubGraphInfo.Nodes.FindByPredicate([](const FDeformerGraphNodeInfo& Node)
	{
		return Node.NodeType == TEXT("GraphTerminal/Entry");
	});
	if (TestNotNull(TEXT("The sub-graph has an entry node"), EntryNode))
	{
		const FString EntryPath = EntryNode->Path;
		AddExpectedErrorPlain(TEXT("cannot be removed"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->RemoveNodes(Deformer, { EntryPath });
	}

	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(500.0, 100.0));
	AddExpectedErrorPlain(TEXT("is not a sub-graph node"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertSubGraphToFunction(Deformer, Kernel.Path, TEXT("FromKernel"), FString(), true);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:FunctionName] Invalid function name 'Bad.Name'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertSubGraphToFunction(Deformer, SubGraphNode.Path, TEXT("Bad.Name"), FString(), true);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:FunctionName] A graph named 'Pulse' already exists"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertSubGraphToFunction(Deformer, SubGraphNode.Path, TEXT("Pulse"), FString(), true);

	Subsystem->AddNode(Deformer, SubGraph, TEXT("SubGraph/Nested"), FVector2D(100.0, 300.0));
	const FDeformerGraphNodeInfo FunctionNode = Subsystem->ConvertSubGraphToFunction(Deformer, SubGraphNode.Path, TEXT("ApplyOffset"), TEXT("Tests"), true);
	TestEqual(TEXT("ConvertSubGraphToFunction replaces the sub-graph node"), FunctionNode.NodeType, FString(TEXT("Function/ApplyOffset")));
	const TArray<FDeformerGraphGraphSummary> GraphsWithFunction = Subsystem->GetDeformerInfo(Deformer).Graphs;
	const FDeformerGraphGraphSummary* NestedGraph = GraphsWithFunction.FindByPredicate([](const FDeformerGraphGraphSummary& Graph) { return Graph.Path.StartsWith(TEXT("ApplyOffset/")); });
	if (TestNotNull(TEXT("The function keeps the nested sub-graph"), NestedGraph))
	{
		AddExpectedErrorPlain(TEXT("is part of a function, which is read-only."), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->RemoveGraph(Deformer, NestedGraph->Path);
		TestEqual(TEXT("RemoveGraph keeps the sub-graph of a function"), Subsystem->GetDeformerInfo(Deformer).Graphs.Num(), GraphsWithFunction.Num());
	}
Subsystem->SetFunctionSettings(Deformer, TEXT("ApplyOffset"), TEXT("Other"), false);
	const FDeformerGraphGraphInfo FunctionInfo = Subsystem->GetGraphInfo(Deformer, TEXT("ApplyOffset"));
	TestTrue(TEXT("SetFunctionSettings sets the settings"), FunctionInfo.Category == TEXT("Other") && !FunctionInfo.bIsPublic);
	TestEqual(TEXT("AddNode calls a local function"), Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Function/ApplyOffset"), FVector2D(100.0, 400.0)).NodeType, FString(TEXT("Function/ApplyOffset")));

	AddExpectedErrorPlain(TEXT("is not a function graph."), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetFunctionSettings(Deformer, UpdateGraph, TEXT("Other"), false);
	AddExpectedErrorPlain(TEXT("[ReadOnly:GraphPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, TEXT("ApplyOffset"), TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D(100.0, 100.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] No function 'NoSuchFunction' in this deformer"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Function/NoSuchFunction"), FVector2D(100.0, 700.0));
	AddExpectedErrorPlain(TEXT("[NotFound:NodeType] No function graph '/Engine/Transient.NoSuchDeformer:NoSuchFunction'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Function//Engine/Transient.NoSuchDeformer:NoSuchFunction"), FVector2D(100.0, 700.0));

	// A private function of another deformer cannot be called.
	UOptimusDeformer* OtherDeformer = NewTransientDeformer();
	const FDeformerGraphNodeInfo OtherSubGraphNode = Subsystem->AddNode(OtherDeformer, UpdateGraph, TEXT("SubGraph/Hidden"), FVector2D(100.0, 100.0));
	Subsystem->ConvertSubGraphToFunction(OtherDeformer, OtherSubGraphNode.Path, TEXT("HiddenFunction"), FString(), false);
	const UOptimusNodeGraph* HiddenFunction = OtherDeformer->ResolveGraphPath(FString(TEXT("HiddenFunction")));
	if (TestNotNull(TEXT("The other deformer has a private function"), HiddenFunction))
	{
		AddExpectedErrorPlain(TEXT("is private to its deformer"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->AddNode(Deformer, UpdateGraph, TEXT("Function/") + HiddenFunction->GetPathName(), FVector2D(100.0, 700.0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeformerGraphScriptingCoverageDataInterfacesTest, "Plugins.DeformerGraph.Scripting.Coverage.DataInterfaces", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeformerGraphScriptingCoverageDataInterfacesTest::RunTest(const FString& Parameters)
{
	using namespace UE::OptimusScripting::CoverageTests;

	UDeformerGraphScriptingSubsystem* Subsystem = GetScriptingSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UOptimusDeformer* Deformer = NewTransientDeformer();

	// Settings are found by reflection, as the data interfaces of the project decide which exist.
	FString BoolSettingClass;
	FString BoolSettingName;
	for (const TSubclassOf<UOptimusComputeDataInterface>& Class : UOptimusComputeDataInterface::GetAllComputeDataInterfaceClasses())
	{
		for (TFieldIterator<FProperty> It(Class); It && BoolSettingName.IsEmpty(); ++It)
		{
			if (!IsEditableSetting(**It))
			{
				continue;
			}
			if (BoolSettingName.IsEmpty() && CastField<FBoolProperty>(*It))
			{
				BoolSettingClass = Class->GetName();
				BoolSettingName = It->GetName();
			}
		}
	}

	const FDeformerGraphNodeInfo Reader = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("DataInterface/OptimusSkinnedMeshDataInterface"), FVector2D(100.0, 100.0));
	const FDeformerGraphNodeInfo Kernel = Subsystem->AddKernel(Deformer, UpdateGraph, TEXT("Inflate"), TEXT("Vertex"), FVector2D(500.0, 100.0));
	AddExpectedErrorPlain(TEXT("is not a data interface node"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetDataInterfaceSetting(Deformer, Kernel.Path, TEXT("Setting"), TEXT("1"));
	AddExpectedErrorPlain(TEXT("[NotFound:SettingName] Data interface node"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetDataInterfaceSetting(Deformer, Reader.Path, TEXT("NoSuchSetting"), TEXT("1"));

	if (!BoolSettingName.IsEmpty())
	{
		const FDeformerGraphNodeInfo Node = Subsystem->AddNode(Deformer, UpdateGraph, TEXT("DataInterface/") + BoolSettingClass, FVector2D(100.0, 400.0));
		const FDeformerGraphNodeInfo Updated = Subsystem->SetDataInterfaceSetting(Deformer, Node.Path, BoolSettingName, TEXT("True"));
		const FDeformerGraphSettingInfo* Setting = FindSetting(Updated, BoolSettingName);
		TestTrue(TEXT("SetDataInterfaceSetting sets the setting"), Setting && Setting->Value == TEXT("True"));
		AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] 'maybe' is not a valid value for setting"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetDataInterfaceSetting(Deformer, Node.Path, BoolSettingName, TEXT("maybe"));
		const FDeformerGraphNodeInfo Unchanged = Subsystem->GetNodeInfo(Deformer, Node.Path);
		Setting = FindSetting(Unchanged, BoolSettingName);
		TestTrue(TEXT("An invalid value leaves the setting as it was"), Setting && Setting->Value == TEXT("True"));
	}
	else
	{
		AddInfo(TEXT("No data interface has a bool setting: the success path and the invalid value error are not covered."));
	}

	// No engine data interface has an asset setting, hence a hidden test one.
	const FString MeshPath = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");
	const FString MeshSettingName = GET_MEMBER_NAME_STRING_CHECKED(UDeformerGraphScriptingTestDataInterface, Mesh);
	const FString TestDataInterfaceType = TEXT("DataInterface/") + UDeformerGraphScriptingTestDataInterface::StaticClass()->GetName();
	TestFalse(TEXT("The test data interface is hidden from the node types"), Subsystem->ListNodeTypes(Deformer, TestDataInterfaceType).ContainsByPredicate([&TestDataInterfaceType](const FDeformerGraphNodeTypeInfo& NodeType)
	{
		return NodeType.NodeType == TestDataInterfaceType;
	}));
	const FDeformerGraphNodeInfo AssetSettingNode = Subsystem->AddNode(Deformer, UpdateGraph, TestDataInterfaceType, FVector2D(100.0, 700.0));
	const FDeformerGraphNodeInfo WithMesh = Subsystem->SetDataInterfaceSetting(Deformer, AssetSettingNode.Path, MeshSettingName, MeshPath);
	const FDeformerGraphSettingInfo* MeshSetting = FindSetting(WithMesh, MeshSettingName);
	TestTrue(TEXT("SetDataInterfaceSetting sets an asset setting"), MeshSetting && MeshSetting->Value.Contains(TEXT("SkeletalCube")));
	{
		Subsystem->SetDataInterfaceSetting(Deformer, AssetSettingNode.Path, MeshSettingName, TEXT("None"));
		const FScopedRefuseEveryReference RefuseEveryReference;
		AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] Cannot reference"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetDataInterfaceSetting(Deformer, AssetSettingNode.Path, MeshSettingName, MeshPath);
		const FDeformerGraphNodeInfo AfterRefusal = Subsystem->GetNodeInfo(Deformer, AssetSettingNode.Path);
		MeshSetting = FindSetting(AfterRefusal, MeshSettingName);
		TestTrue(TEXT("A refused reference leaves the setting as it was"), MeshSetting && !MeshSetting->Value.Contains(TEXT("SkeletalCube")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
