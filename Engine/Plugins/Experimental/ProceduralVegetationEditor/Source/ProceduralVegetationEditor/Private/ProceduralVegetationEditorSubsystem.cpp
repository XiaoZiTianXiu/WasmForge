// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProceduralVegetationEditorSubsystem.h"

#include "Algo/AllOf.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Data/Registry/PCGDataTypeCommon.h"
#include "DataTypes/PVMeshData.h"
#include "Editor.h"
#include "Editor/IPCGEditorModule.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Exporter/PVExporter.h"
#include "Facades/PVAttributesNames.h"
#include "FileHelpers.h"
#include "Helpers/PVExportHelper.h"
#include "IAssetTools.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Logging/LogVerbosity.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "Nodes/PVBaseSettings.h"
#include "Nodes/PVExportSettings.h"
#include "PCGCommon.h"
#include "PCGDefaultExecutionSource.h"
#include "PCGGraph.h"
#include "PCGGraphExecutionInspection.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGSettings.h"
#include "ProceduralVegetation.h"
#include "ProceduralVegetationFactory.h"
#include "ScopedTransaction.h"
#include "SkinnedAssetCompiler.h"
#include "StaticMeshCompiler.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Subsystems/IPCGBaseSubsystem.h"
#include "Subsystems/PCGEngineSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/PackageReload.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "Utils/PCGExtraCapture.h"
#include "Utils/PCGNodeVisualLogs.h"

#define LOCTEXT_NAMESPACE "ProceduralVegetationEditorSubsystem"

namespace UE::ProceduralVegetationEditor::SubsystemPrivate
{
	// INVALID_OBJECTNAME_CHARACTERS without the space: generated node names such as "Manual Edit_0" contain spaces.
	static const TCHAR* const InvalidNodeNameCharacters = TEXT("\"',/.:|&!~\n\r\t@#(){}[]=;^%$`");

	// These asset classes are private to the ProceduralVegetation module, so they're found by path.
	static const TCHAR* const DataAssetClassPaths[] =
	{
		TEXT("/Script/ProceduralVegetation.ProceduralVegetationGrowerPreset"),
		TEXT("/Script/ProceduralVegetation.ProceduralVegetationGrowthDataAsset"),
		TEXT("/Script/ProceduralVegetation.ProceduralVegetationPlantProfileDataAsset"),
	};
	
	// PVE's export creates or rebuilds Nanite foliage part meshes next to the foliage meshes they come from without
	// returning them, so they're found as mesh packages it leaves dirty.
	static TSet<FString> GetDirtyMeshPackageNames()
	{
		TArray<UPackage*> DirtyPackages;
		FEditorFileUtils::GetDirtyContentPackages(DirtyPackages);
		TSet<FString> PackageNames;
		for (UPackage* Package : DirtyPackages)
		{
			const UObject* Asset = Package ? Package->FindAssetInPackage() : nullptr;
			if (Asset && (Asset->IsA<UStaticMesh>() || Asset->IsA<USkeletalMesh>()))
			{
				PackageNames.Add(Package->GetName());
			}
		}
		return PackageNames;
	}

	// FName asserts on strings of NAME_SIZE characters or more, so caller text that becomes an FName is checked first.
	static bool CheckNameLengthOrRaise(const TCHAR* FunctionName, const TCHAR* ParamName, const FString& Value)
	{
		if (Value.Len() < NAME_SIZE)
		{
			return true;
		}

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("%s: %s is %d characters long; the limit is %d."), FunctionName, ParamName, Value.Len(), NAME_SIZE - 1));
		return false;
	}
	
	// Asset registry folder paths have no trailing slash, so "/Game/PVE/" would otherwise match nothing.
	static bool AddFolderFilterOrRaise(const TCHAR* FunctionName, const FString& FolderPath, FARFilter& OutFilter)
	{
		FString NormalizedFolderPath = FolderPath;
		NormalizedFolderPath.RemoveFromEnd(TEXT("/"));
		if (NormalizedFolderPath.IsEmpty())
		{
			return true;
		}

		if (!CheckNameLengthOrRaise(FunctionName, TEXT("FolderPath"), NormalizedFolderPath))
		{
			return false;
		}

		if (!IAssetRegistry::GetChecked().PathExists(NormalizedFolderPath))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("%s: Folder '%s' doesn't exist."), FunctionName, *FolderPath));
			return false;
		}

		OutFilter.PackagePaths.Add(FName(*NormalizedFolderPath));
		OutFilter.bRecursivePaths = true;
		return true;
	}
	
	// Deprecated PVE nodes are marked with meta=(DeprecatedNode) rather than CLASS_Deprecated, so both are checked.
	// Nodes that don't derive from UPVBaseSettings (e.g. the subgraph node and Point Scatter) aren't listed yet.
	// Classes replaced by Live Coding stay alive until garbage collection, so those are skipped too.
	static bool IsAddableNodeClass(const UClass* Class)
	{
		if (!Class || !Class->IsChildOf(UPVBaseSettings::StaticClass()) ||
			Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			return false;
		}
#if WITH_EDITORONLY_DATA
		if (Class->HasMetaData(TEXT("DeprecatedNode")))
		{
			return false;
		}
#endif
		return true;
	}

	static UClass* FindNodeClass(const FString& NodeTypeName)
	{
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* Class = *It;
			if (!IsAddableNodeClass(Class))
			{
				continue;
			}

			const UPCGSettings* DefaultSettings = Cast<UPCGSettings>(Class->GetDefaultObject());
			// Case-sensitive, as documented: FString's == ignores case.
			if (DefaultSettings && DefaultSettings->GetDefaultNodeName().ToString().Equals(NodeTypeName, ESearchCase::CaseSensitive))
			{
				return Class;
			}
		}
		return nullptr;
	}

	static UClass* FindNodeClassOrRaise(const TCHAR* FunctionName, const FString& NodeTypeName)
	{
		UClass* SettingsClass = FindNodeClass(NodeTypeName);
		if (!SettingsClass)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%s: Unknown PVE node type '%s'. Use ListNodeTypes for the valid names; they're case-sensitive."), FunctionName, *NodeTypeName));
		}
		return SettingsClass;
	}

	// Asset instances (UProceduralVegetationInstance) are refused: their graph belongs to the parent asset.
	static UProceduralVegetationGraph* ResolvePVEGraph(UObject* GraphOrAsset)
	{
		if (UProceduralVegetation* Asset = Cast<UProceduralVegetation>(GraphOrAsset))
		{
			return Cast<UProceduralVegetationGraph>(Asset->GetGraph());
		}
		return Cast<UProceduralVegetationGraph>(GraphOrAsset);
	}
	
	// The factory copies whole assets, so a graph resolves to the asset that owns it.
	static UProceduralVegetation* ResolveSourceAssetOrRaise(UObject* Source)
	{
		if (UProceduralVegetation* SourceAsset = Cast<UProceduralVegetation>(Source))
		{
			if (!Cast<UProceduralVegetationGraph>(SourceAsset->GetGraph()))
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("CreateGraph: Source '%s' has no graph to copy."), *SourceAsset->GetPathName()));
				return nullptr;
			}
			return SourceAsset;
		}
		
		if (const UProceduralVegetationInstance* Instance = Cast<UProceduralVegetationInstance>(Source))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("CreateGraph: Source '%s' is the instance inside a Subgraph node, not a PVE asset. It points at '%s'; pass that asset instead."),
				*Source->GetPathName(), *GetPathNameSafe(Instance->GetProceduralVegetationAsset())));
			return nullptr;
		}
		
		if (const UProceduralVegetationGraph* SourceGraph = Cast<UProceduralVegetationGraph>(Source))
		{
			UProceduralVegetation* OwningAsset = Cast<UProceduralVegetation>(SourceGraph->GetOuter());
			if (OwningAsset && OwningAsset->GetGraph() == SourceGraph)
			{
				return OwningAsset;
			}
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("CreateGraph: Source '%s' isn't the main graph of a PVE asset (e.g. an embedded subgraph). Pass the PVE asset that contains it."),
				*Source->GetPathName()));
			return nullptr;
		}
		
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateGraph: Source '%s' isn't a PVE asset or PVE graph."), *GetPathNameSafe(Source)));
		return nullptr;
	}

	// Single place for asset path rules, so editor-specific rules (e.g. for UEFN) can be added here later.
	static bool ResolveTargetPackagePath(const FString& FolderPath, const FString& AssetName, FString& OutPackagePath, FString& OutAssetName, FText& OutReason)
	{
		const FString RequestedPackageName = FolderPath / AssetName;
		if (!FPackageName::IsValidLongPackageName(RequestedPackageName, /*bIncludeReadOnlyRoots=*/false, &OutReason))
		{
			return false;
		}

		FString UniquePackageName;
		IAssetTools::Get().CreateUniqueAssetName(RequestedPackageName, FString(), UniquePackageName, OutAssetName);
		OutPackagePath = FPackageName::GetLongPackagePath(UniquePackageName);
		return true;
	}

	// Single place for asset write permissions, so editor-specific rules (e.g. for UEFN) can be added here later.
	static bool CanWriteAsset(const FString& PackagePath, const FString& AssetName, FText& OutReason)
	{
		return true;
	}

	static FPVEPinSchema MakePinSchema(const FPCGPinProperties& PinProperties)
	{
		FPVEPinSchema Pin;
		Pin.Label = PinProperties.Label.ToString();
		Pin.TypeIdentifier = PinProperties.AllowedTypes.ToString();
		Pin.bRequired = PinProperties.IsRequiredPin();
		Pin.bAllowMultipleConnections = PinProperties.AllowsMultipleConnections();
#if WITH_EDITORONLY_DATA
		Pin.Tooltip = PinProperties.Tooltip.ToString();
#endif
		return Pin;
	}

	// Embedded subgraphs only run inside their parent graph, so they can't be executed on their own.
	static UProceduralVegetationGraph* ResolveExecutableGraph(const TCHAR* FunctionName, UObject* GraphOrAsset, FString& OutError)
	{
		UProceduralVegetationGraph* Graph = ResolvePVEGraph(GraphOrAsset);
		if (!Graph)
		{
			OutError = FString::Printf(TEXT("%s: '%s' isn't a PVE graph or PVE asset."), FunctionName, *GetPathNameSafe(GraphOrAsset));
			return nullptr;
		}

		if (Graph->IsEmbeddedSubgraph())
		{
			OutError = FString::Printf(
				TEXT("%s: '%s' is an embedded subgraph, which only runs inside its parent graph. Pass the PVE asset that contains it."),
				FunctionName, *Graph->GetPathName());
			return nullptr;
		}

		return Graph;
	}

	// The same per-node warnings and errors PCG's ExecuteTransientGraphAsync reports.
	static TArray<FPVEExecutionMessage> GatherExecutionMessages(UPCGDefaultExecutionSource& ExecutionSource, bool& bOutHasErrors)
	{
		bOutHasErrors = false;
		TArray<FPVEExecutionMessage> Messages;
		for (const TPair<TWeakObjectPtr<const UPCGNode>, TArray<PCGUtils::FCapturedMessage>>& NodeMessages : ExecutionSource.GetExecutionState().GetExtraCapture().GetCapturedMessages())
		{
			const UPCGNode* Node = NodeMessages.Key.Get();
			for (const PCGUtils::FCapturedMessage& CapturedMessage : NodeMessages.Value)
			{
				FPVEExecutionMessage& Message = Messages.AddDefaulted_GetRef();
				Message.NodeName = Node ? Node->GetName() : FString();
				Message.Severity = ::ToString(CapturedMessage.Verbosity);
				Message.Message = CapturedMessage.Message;
				bOutHasErrors |= CapturedMessage.Verbosity == ELogVerbosity::Error;
			}
		}
		return Messages;
	}

	static FString DescribeExportStop(const UProceduralVegetationGraph& Graph, const FPVEGraphExport& Export, const FString& StopCause)
	{
		if (Export.Entries.IsEmpty())
		{
			return FString::Printf(TEXT("Export: The export of '%s' %s. Nothing was exported."), *Graph.GetPathName(), *StopCause);
		}

		TArray<FString> CreatedAssets;
		for (const FPVEExportedNode& Node : Export.Result.Nodes)
		{
			CreatedAssets.Append(Node.CreatedAssets);
		}
		return FString::Printf(TEXT("Export: The export of '%s' %s after %d of %d Export nodes. %s Call GetExportState for each node's status."),
			*Graph.GetPathName(), *StopCause, Export.Result.Nodes.Num(), Export.NodeNames.Num(),
			CreatedAssets.IsEmpty() ? TEXT("No assets were created.") : *FString::Printf(TEXT("Created: %s."), *FString::Join(CreatedAssets, TEXT(", "))));
	}
}

UObject* UProceduralVegetationEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UProceduralVegetationEditorSubsystem>() : nullptr;
}

void UProceduralVegetationEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Executions run without a world, so PCG reports them done through its engine subsystem.
	if (UPCGEngineSubsystem* PCGEngineSubsystem = UPCGEngineSubsystem::Get())
	{
		PCGEngineSubsystem->GetOnPCGSourceGenerationDone().AddUObject(this, &UProceduralVegetationEditorSubsystem::OnPCGSourceGenerationDone);
	}
	FEditorDelegates::OnAssetsPreDelete.AddUObject(this, &UProceduralVegetationEditorSubsystem::OnAssetsPreDelete);
	FCoreUObjectDelegates::OnPackageReloaded.AddUObject(this, &UProceduralVegetationEditorSubsystem::OnPackageReloaded);
}

void UProceduralVegetationEditorSubsystem::Deinitialize()
{
	TArray<TObjectPtr<UProceduralVegetationGraph>> ExportedGraphs;
	GraphExports.GetKeys(ExportedGraphs);
	for (UProceduralVegetationGraph* Graph : ExportedGraphs)
	{
		FinishExport(Graph, TEXT("was stopped because the editor is closing"), /*bCanSave=*/false);
	}
	GraphExports.Reset();
	if (ExportTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ExportTicker);
		ExportTicker.Reset();
	}

	TArray<TObjectPtr<UProceduralVegetationGraph>> ExecutedGraphs;
	GraphExecutions.GetKeys(ExecutedGraphs);
	for (UProceduralVegetationGraph* Graph : ExecutedGraphs)
	{
		ReleaseExecution(Graph);
	}

	if (CancellationTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(CancellationTicker);
		CancellationTicker.Reset();
	}

	FCoreUObjectDelegates::OnPackageReloaded.RemoveAll(this);
	FEditorDelegates::OnAssetsPreDelete.RemoveAll(this);
	if (UPCGEngineSubsystem* PCGEngineSubsystem = UPCGEngineSubsystem::Get())
	{
		PCGEngineSubsystem->GetOnPCGSourceGenerationDone().RemoveAll(this);
	}

	Super::Deinitialize();
}

UProceduralVegetationGraph* UProceduralVegetationEditorSubsystem::CreateGraph(const FString& Name, const FString& Path, UObject* Source)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	if (Name.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateGraph: Name must be provided."));
		return nullptr;
	}

	if (!CheckNameLengthOrRaise(TEXT("CreateGraph"), TEXT("The asset path"), Path / Name))
	{
		return nullptr;
	}

	UProceduralVegetation* SourceAsset = nullptr;
	if (Source)
	{
		SourceAsset = ResolveSourceAssetOrRaise(Source);
		if (!SourceAsset)
		{
			return nullptr;
		}
	}

	FString PackagePath;
	FString AssetName;
	FText Reason;
	if (!ResolveTargetPackagePath(Path, Name, PackagePath, AssetName, Reason))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateGraph: '%s/%s' isn't a valid asset path: %s"), *Path, *Name, *Reason.ToString()));
		return nullptr;
	}

	if (!CanWriteAsset(PackagePath, AssetName, Reason))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateGraph: Can't create an asset in '%s': %s"), *PackagePath, *Reason.ToString()));
		return nullptr;
	}

	UProceduralVegetationFactory* Factory = NewObject<UProceduralVegetationFactory>();
	Factory->SetSourceAsset(SourceAsset);
	UProceduralVegetation* Asset = Cast<UProceduralVegetation>(
		IAssetTools::Get().CreateAsset(AssetName, PackagePath, UProceduralVegetation::StaticClass(), Factory));
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateGraph: Failed to create '%s' in '%s'."), *AssetName, *PackagePath));
		return nullptr;
	}

	return Cast<UProceduralVegetationGraph>(Asset->GetGraph());
}

TArray<FString> UProceduralVegetationEditorSubsystem::ListNodeTypes() const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	TArray<FString> NodeTypeNames;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (!IsAddableNodeClass(*It))
		{
			continue;
		}

		if (const UPCGSettings* DefaultSettings = Cast<UPCGSettings>(It->GetDefaultObject()))
		{
			NodeTypeNames.Add(DefaultSettings->GetDefaultNodeName().ToString());
		}
	}
	NodeTypeNames.Sort();
	return NodeTypeNames;
}

FPVENodeDescription UProceduralVegetationEditorSubsystem::DescribeNode(const FString& NodeTypeName) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	const UClass* SettingsClass = FindNodeClassOrRaise(TEXT("DescribeNode"), NodeTypeName);
	if (!SettingsClass)
	{
		return FPVENodeDescription();
	}

	const UPCGSettings* DefaultSettings = CastChecked<UPCGSettings>(SettingsClass->GetDefaultObject());

	FPVENodeDescription Description;
	Description.TypeName = NodeTypeName;
	Description.DefaultTitle = DefaultSettings->GetDefaultNodeTitle().ToString();
	Description.Tooltip = DefaultSettings->GetNodeTooltipText().ToString();
	return Description;
}

UProceduralVegetationGraph* UProceduralVegetationEditorSubsystem::GetGraph(UObject* Asset) const
{
	if (const UProceduralVegetationInstance* Instance = Cast<UProceduralVegetationInstance>(Asset))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetGraph: '%s' is the instance inside a Subgraph node, not a PVE asset. It points at '%s'; call GetGraph on that asset instead."),
			*Asset->GetPathName(), *GetPathNameSafe(Instance->GetProceduralVegetationAsset())));
		return nullptr;
	}

	UProceduralVegetation* PVEAsset = Cast<UProceduralVegetation>(Asset);
	if (!PVEAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetGraph: '%s' isn't a PVE asset."), *GetPathNameSafe(Asset)));
		return nullptr;
	}

	UProceduralVegetationGraph* Graph = Cast<UProceduralVegetationGraph>(PVEAsset->GetGraph());
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetGraph: PVE asset '%s' has no graph."), *PVEAsset->GetPathName()));
	}
	return Graph;
}

TArray<FPVEDataAssetSummary> UProceduralVegetationEditorSubsystem::ListDataAssets(const FString& ClassName, const FString& FolderPath, const FString& NameContains) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FARFilter Filter;
	Filter.bRecursiveClasses = true;

	TArray<FString> KnownClassNames;
	for (const TCHAR* ClassPath : DataAssetClassPaths)
	{
		const UClass* Class = UClass::TryFindTypeSlow<UClass>(ClassPath, EFindFirstObjectOptions::ExactClass);
		if (!ensureMsgf(Class, TEXT("ListDataAssets: PVE data asset class '%s' was not found; it may have been renamed."), ClassPath))
		{
			continue;
		}

		KnownClassNames.Add(Class->GetName());
		if (ClassName.IsEmpty() || Class->GetName() == ClassName)
		{
			Filter.ClassPaths.Add(Class->GetClassPathName());
		}
	}

	if (!ClassName.IsEmpty() && Filter.ClassPaths.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("ListDataAssets: Unknown ClassName '%s'. Use one of: %s."), *ClassName, *FString::Join(KnownClassNames, TEXT(", "))));
		return {};
	}

	if (Filter.ClassPaths.IsEmpty())
	{
		return {};
	}

	if (!AddFolderFilterOrRaise(TEXT("ListDataAssets"), FolderPath, Filter))
	{
		return {};
	}

	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);

	TArray<FPVEDataAssetSummary> Summaries;
	for (const FAssetData& Asset : Assets)
	{
		const FString AssetName = Asset.AssetName.ToString();
		if (!NameContains.IsEmpty() && !AssetName.Contains(NameContains))
		{
			continue;
		}

		FPVEDataAssetSummary& Summary = Summaries.AddDefaulted_GetRef();
		Summary.Path = Asset.GetSoftObjectPath().ToString();
		Summary.ClassName = Asset.AssetClassPath.GetAssetName().ToString();
		Summary.DisplayName = AssetName;
	}
	return Summaries;
}

TArray<FString> UProceduralVegetationEditorSubsystem::ListAssets(const FString& FolderPath, const FString& NameContains) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FARFilter Filter;
	Filter.ClassPaths.Add(UProceduralVegetation::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;
	if (!AddFolderFilterOrRaise(TEXT("ListAssets"), FolderPath, Filter))
	{
		return {};
	}

	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);

	TArray<FString> AssetPaths;
	for (const FAssetData& Asset : Assets)
	{
		if (NameContains.IsEmpty() || Asset.AssetName.ToString().Contains(NameContains))
		{
			AssetPaths.Add(Asset.GetSoftObjectPath().ToString());
		}
	}
	AssetPaths.Sort();
	return AssetPaths;
}

FPVEAddNodeResult UProceduralVegetationEditorSubsystem::AddNode(
	UObject* GraphOrAsset,
	const FString& NodeTypeName,
	const FString& NodeName,
	const FString& NodeTitle,
	const FString& NodeComment,
	int32 PositionX,
	int32 PositionY)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	UProceduralVegetationGraph* Graph = ResolvePVEGraph(GraphOrAsset);
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("AddNode: '%s' isn't a PVE graph or PVE asset. PVE nodes can only be added to PVE graphs."), *GetPathNameSafe(GraphOrAsset)));
		return FPVEAddNodeResult();
	}

	UClass* SettingsClass = FindNodeClassOrRaise(TEXT("AddNode"), NodeTypeName);
	if (!SettingsClass)
	{
		return FPVEAddNodeResult();
	}
	
	// Checked before anything is created, so a rejected call leaves the graph untouched.
	if (!CheckNameLengthOrRaise(TEXT("AddNode"), TEXT("NodeName"), NodeName)
	|| !CheckNameLengthOrRaise(TEXT("AddNode"), TEXT("NodeTitle"), NodeTitle))
	{
		  return FPVEAddNodeResult();
	}

	const bool bNameRequested = !NodeName.IsEmpty();
	if (bNameRequested)
	{
		FText Reason;
		if (!FName::IsValidXName(*NodeName, InvalidNodeNameCharacters, &Reason))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("AddNode: '%s' isn't a valid node name: %s"), *NodeName, *Reason.ToString()));
			return FPVEAddNodeResult();
		}

		if (const UObject* ExistingObject = StaticFindObjectFast(UObject::StaticClass(), Graph, FName(*NodeName)))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("AddNode: Node name '%s' is already used in this graph (by '%s'). Choose another name, or leave it empty to have one generated."),
				*NodeName, *ExistingObject->GetName()));
			return FPVEAddNodeResult();
		}
	}

	FScopedTransaction Transaction(LOCTEXT("AddNodeTransaction", "Add PVE Node"));
	Graph->Modify();

	UPCGSettings* DefaultNodeSettings = nullptr;
	UPCGNode* CreatedNode = Graph->AddNodeOfType(SettingsClass, DefaultNodeSettings);
	if (!CreatedNode)
	{
		Transaction.Cancel();
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddNode: Failed to add a '%s' node."), *NodeTypeName));
		return FPVEAddNodeResult();
	}

	if (bNameRequested)
	{
		CreatedNode->Rename(*NodeName, /*NewOuter=*/nullptr, REN_DontCreateRedirectors);
	}

	if (!NodeTitle.IsEmpty())
	{
		CreatedNode->SetNodeTitle(FName(*NodeTitle));
	}
	CreatedNode->NodeComment = NodeComment;
	CreatedNode->bCommentBubblePinned = false;
	CreatedNode->bCommentBubbleVisible = !NodeComment.IsEmpty();
	CreatedNode->SetNodePosition(PositionX, PositionY);

	Graph->MarkPackageDirty();
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);

	FPVEAddNodeResult Result;
	Result.Node = CreatedNode;
	Result.Name = CreatedNode->GetName();
	Result.bNameGenerated = !bNameRequested;
	Result.TypeName = NodeTypeName;
	Result.Title = CreatedNode->GetNodeTitle(EPCGNodeTitleType::ListView).ToString();
	return Result;
}

FPVENodeSchema UProceduralVegetationEditorSubsystem::GetNodeSchema(const FString& NodeTypeName) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	const UClass* SettingsClass = FindNodeClassOrRaise(TEXT("GetNodeSchema"), NodeTypeName);
	if (!SettingsClass)
	{
		return FPVENodeSchema();
	}

	const UPCGSettings* DefaultSettings = CastChecked<UPCGSettings>(SettingsClass->GetDefaultObject());

	FPVENodeSchema Schema;
	Schema.TypeName = NodeTypeName;

	// InputPinProperties() rather than AllInputPinProperties(): the automatic params pin isn't something to connect by hand.
	for (const FPCGPinProperties& PinProperties : DefaultSettings->InputPinProperties())
	{
		Schema.InputPins.Add(MakePinSchema(PinProperties));
	}
	for (const FPCGPinProperties& PinProperties : DefaultSettings->OutputPinProperties())
	{
		Schema.OutputPins.Add(MakePinSchema(PinProperties));
	}
	return Schema;
}

TArray<FPVEPinConnectionHint> UProceduralVegetationEditorSubsystem::SuggestPinConnections(const UPCGNode* FromNode, const UPCGNode* ToNode) const
{
	if (!FromNode || !ToNode)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SuggestPinConnections: Both FromNode and ToNode must be existing nodes."));
		return {};
	}

	TArray<FPVEPinConnectionHint> Hints;
	for (const UPCGPin* OutputPin : FromNode->GetOutputPins())
	{
		if (!OutputPin)
		{
			continue;
		}

		for (const UPCGPin* InputPin : ToNode->GetInputPins())
		{
			if (!InputPin)
			{
				continue;
			}

			// The same check PCG applies when connecting, so a suggestion here is one a connect call accepts.
			const EPCGDataTypeCompatibilityResult Compatibility = OutputPin->GetCompatibilityWithOtherPin(InputPin);
			if (!PCGDataTypeCompatibilityResult::IsValid(Compatibility))
			{
				continue;
			}

			FPVEPinConnectionHint& Hint = Hints.AddDefaulted_GetRef();
			Hint.FromPinLabel = OutputPin->Properties.Label.ToString();
			Hint.ToPinLabel = InputPin->Properties.Label.ToString();
			Hint.bDirectMatch = Compatibility == EPCGDataTypeCompatibilityResult::Compatible;
			if (Compatibility == EPCGDataTypeCompatibilityResult::RequireConversion)
			{
				Hint.Note = TEXT("Requires an implicit conversion node");
			}
			else if (Compatibility == EPCGDataTypeCompatibilityResult::RequireFilter)
			{
				Hint.Note = TEXT("Requires a filter node");
			}
		}
	}
	return Hints;
}

UPVEExecutionAsyncResult* UProceduralVegetationEditorSubsystem::ExecuteGraph(UObject* GraphOrAsset)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	UPVEExecutionAsyncResult* Result = NewObject<UPVEExecutionAsyncResult>();

	FString Error;
	UProceduralVegetationGraph* Graph = ResolveExecutableGraph(TEXT("ExecuteGraph"), GraphOrAsset, Error);
	if (!Graph)
	{
		Result->SetError(Error);
		return Result;
	}

	if (const FPVEGraphExecution* Existing = GraphExecutions.Find(Graph))
	{
		if (Existing->PendingResult)
		{
			Result->SetError(FString::Printf(
				TEXT("ExecuteGraph: '%s' is already executing. Wait for it to finish, or call CancelExecution."), *Graph->GetPathName()));
			return Result;
		}
	}

	// Executing would release the outputs an export of this graph reads.
	if (const FPVEGraphExport* Export = GraphExports.Find(Graph); Export && Export->PendingResult)
	{
		Result->SetError(FString::Printf(
			TEXT("ExecuteGraph: '%s' has an export waiting or running. Wait for it to finish, or call CancelExport."), *Graph->GetPathName()));
		return Result;
	}

	ReleaseExecution(Graph);

	UPCGDefaultExecutionSource* ExecutionSource = IPCGBaseSubsystem::CreateExecutionSource<UPCGDefaultExecutionSource>({ .GraphInterface = Graph });
	if (!ExecutionSource)
	{
		Result->SetError(FString::Printf(TEXT("ExecuteGraph: Couldn't start executing '%s'."), *Graph->GetPathName()));
		return Result;
	}

	// PCG re-executes a default execution source on every graph change. Here results change only on
	// ExecuteGraph, and graph changes mark the kept execution out of date instead.
	Graph->OnGraphChangedDelegate.RemoveAll(ExecutionSource);
	Graph->OnGraphChangedDelegate.AddUObject(this, &UProceduralVegetationEditorSubsystem::OnExecutedGraphChanged);
	ExecutionSource->GetExecutionState().GetInspection().EnableInspection();

	// Added before Generate(), which can report a failure to start straight away.
	FPVEGraphExecution& Execution = GraphExecutions.Add(Graph);
	Execution.ExecutionSource = ExecutionSource;
	Execution.PendingResult = Result;

	// Callers such as MCP clients can cancel the result. Its cancellation token has no callback, so it's polled.
	if (!CancellationTicker.IsValid())
	{
		CancellationTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			return ReleaseCancelledExecutions();
		}));
	}

	ExecutionSource->Generate();
	return Result;
}

void UProceduralVegetationEditorSubsystem::ReleaseExecution(UProceduralVegetationGraph* Graph)
{
	// Forgotten before cancelling: PCG reports a cancellation during Cancel(), and whoever awaits the result may start
	// a new execution of the same graph from there. With the entry already gone, the report is ignored and nothing
	// below can remove that new execution.
	FPVEGraphExecution Execution;
	if (!GraphExecutions.RemoveAndCopyValue(Graph, Execution))
	{
		return;
	}

	if (Graph)
	{
		Graph->OnGraphChangedDelegate.RemoveAll(this);
	}

	if (UPCGDefaultExecutionSource* ExecutionSource = Execution.ExecutionSource)
	{
		if (Execution.PendingResult)
		{
			ExecutionSource->GetExecutionState().Cancel();
		}

		// The public parts of the clean-up PCG does when it drops an execution source, so its per-source editor records
		// don't build up. IPCGEditorModule::ClearExecutionMetadata isn't public in this branch, so the executed-stack
		// records stay until the editor closes. The graph is unhooked as the PVE editor does when it closes, so the
		// graph's asset can be deleted.
		ExecutionSource->GetExecutionState().GetInspection().ClearInspectionData();
		if (IPCGEditorModule* PCGEditorModule = IPCGEditorModule::Get())
		{
			PCGEditorModule->GetNodeVisualLogsMutable().ClearLogs(ExecutionSource);
		}
		ExecutionSource->SetGraphInterface(nullptr);
		ExecutionSource->MarkAsGarbage();
	}

	if (Execution.PendingResult && !Execution.PendingResult->bIsComplete)
	{
		Execution.PendingResult->SetError(FString::Printf(TEXT("ExecuteGraph: The execution of '%s' was cancelled."), *GetPathNameSafe(Graph)));
	}

	// A waiting export can't go ahead without the execution it was waiting for, unless a callback on the completed result
	// started a new execution, which the export then waits for instead.
	const FPVEGraphExport* Export = GraphExports.Find(Graph);
	if (Export && Export->PendingResult && Export->bIsWaitingForExecution && !GraphExecutions.Contains(Graph))
	{
		StopExport(Graph, TEXT("was stopped because the execution it was waiting for didn't finish"), /*bForget=*/false);
	}
}

bool UProceduralVegetationEditorSubsystem::CancelExecution(UObject* GraphOrAsset)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FString Error;
	UProceduralVegetationGraph* Graph = ResolveExecutableGraph(TEXT("CancelExecution"), GraphOrAsset, Error);
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return false;
	}

	const FPVEGraphExecution* Execution = GraphExecutions.Find(Graph);
	if (!Execution || !Execution->PendingResult)
	{
		return false;
	}

	// A cancelled execution's outputs are incomplete, so it isn't kept.
	ReleaseExecution(Graph);
	return true;
}

FPVEExecutionState UProceduralVegetationEditorSubsystem::GetExecutionState(UObject* GraphOrAsset) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FPVEExecutionState State;
	FString Error;
	UProceduralVegetationGraph* Graph = ResolveExecutableGraph(TEXT("GetExecutionState"), GraphOrAsset, Error);
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return State;
	}

	// Only finished or in-progress executions are kept; cancelled and stopped ones are released.
	if (const FPVEGraphExecution* Execution = GraphExecutions.Find(Graph))
	{
		State.bIsRunning = Execution->PendingResult != nullptr;
		State.bHasResult = !State.bIsRunning;
		State.bIsOutOfDate = Execution->bIsOutOfDate;
	}
	return State;
}

TArray<FPVEExportNodeSettings> UProceduralVegetationEditorSubsystem::GetExportSettings(UObject* GraphOrAsset, const FString& ExportNode) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	TArray<FPVEExportNodeSettings> ExportNodes;
	FString Error;
	const UProceduralVegetationGraph* Graph = ResolveExecutableGraph(TEXT("GetExportSettings"), GraphOrAsset, Error);
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return ExportNodes;
	}

	// The settings set on the node, like the editor's Export uses.
	const TArray<UPCGNode*> AllExportNodes = PV::Export::Internal::GetExportNodes(*Graph);
	for (const UPCGNode* Node : AllExportNodes)
	{
		// Node names are object names, which don't depend on case.
		if (ExportNode.IsEmpty() || Node->GetName().Equals(ExportNode, ESearchCase::IgnoreCase))
		{
			FPVEExportNodeSettings& Entry = ExportNodes.AddDefaulted_GetRef();
			Entry.NodeName = Node->GetName();
			Entry.Settings = CastChecked<UPVExportSettings>(Node->GetSettings())->ExportSettings;
		}
	}

	if (!ExportNode.IsEmpty() && ExportNodes.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetExportSettings: '%s' has no Export node named '%s'. %s"),
			*Graph->GetPathName(), *ExportNode, *PV::Export::Internal::DescribeExportNodes(AllExportNodes)));
	}
	return ExportNodes;
}

FPVEExportSupport UProceduralVegetationEditorSubsystem::GetExportSupport() const
{
	const PV::Export::Internal::FNaniteExportSupport NaniteSupport = PV::Export::Internal::GetNaniteExportSupport();
	FPVEExportSupport Support;
	Support.bNaniteSupported = NaniteSupport.bNaniteSupported;
	Support.bNaniteFoliageSupported = NaniteSupport.bNaniteFoliageSupported;
	Support.bNaniteVoxelsSupported = NaniteSupport.bNaniteVoxelsSupported;
	return Support;
}

UPVEExportAsyncResult* UProceduralVegetationEditorSubsystem::Export(UObject* GraphOrAsset, const FString& ExportNode, bool bSave, bool bOverwriteExisting)
{
	return StartExport(TEXT("Export"), GraphOrAsset, ExportNode, nullptr, bSave, bOverwriteExisting);
}

UPVEExportAsyncResult* UProceduralVegetationEditorSubsystem::ExportWithSettings(UObject* GraphOrAsset, const FString& ExportNode, const FPVExportParams& Settings, bool bSave, bool bOverwriteExisting)
{
	return StartExport(TEXT("ExportWithSettings"), GraphOrAsset, ExportNode, &Settings, bSave, bOverwriteExisting);
}

UPVEExportAsyncResult* UProceduralVegetationEditorSubsystem::StartExport(const TCHAR* FunctionName, UObject* GraphOrAsset, const FString& ExportNode, const FPVExportParams* SettingsOverride, bool bSave, bool bOverwriteExisting)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;
	using namespace PV::Export::Internal;

	UPVEExportAsyncResult* Result = NewObject<UPVEExportAsyncResult>();

	FString Error;
	UProceduralVegetationGraph* Graph = ResolveExecutableGraph(FunctionName, GraphOrAsset, Error);
	if (!Graph)
	{
		Result->SetError(Error);
		return Result;
	}

	// Exported meshes link back to the PVE asset they came from (PV::Export::Internal::AttachProceduralVegetationLink).
	if (!Cast<UProceduralVegetation>(Graph->GetOuter()))
	{
		Result->SetError(FString::Printf(TEXT("%s: '%s' isn't inside a PVE asset. Export from a PVE asset or the graph inside one."), FunctionName, *Graph->GetPathName()));
		return Result;
	}

	if (const FPVEGraphExport* Existing = GraphExports.Find(Graph); Existing && Existing->PendingResult)
	{
		Result->SetError(FString::Printf(TEXT("%s: '%s' is already exporting. Wait for it to finish, or call CancelExport."), FunctionName, *Graph->GetPathName()));
		return Result;
	}

	const TArray<UPCGNode*> ExportNodes = GetExportNodes(*Graph);
	TArray<FExportTarget> Targets;
	for (const UPCGNode* Node : ExportNodes)
	{
		// Node names are object names, which don't depend on case.
		if (ExportNode.IsEmpty() || Node->GetName().Equals(ExportNode, ESearchCase::IgnoreCase))
		{
			FExportTarget& Target = Targets.AddDefaulted_GetRef();
			Target.NodeName = Node->GetName();
			Target.Params = SettingsOverride ? *SettingsOverride : CastChecked<UPVExportSettings>(Node->GetSettings())->ExportSettings;
		}
	}

	if (Targets.IsEmpty())
	{
		Result->SetError(ExportNode.IsEmpty()
			? FString::Printf(TEXT("%s: '%s' has no Export nodes."), FunctionName, *Graph->GetPathName())
			: FString::Printf(TEXT("%s: '%s' has no Export node named '%s'. %s"), FunctionName, *Graph->GetPathName(), *ExportNode, *DescribeExportNodes(ExportNodes)));
		return Result;
	}

	if (SettingsOverride && Targets.Num() > 1)
	{
		Result->SetError(FString::Printf(TEXT("%s: '%s' has %d Export nodes; name the one to export with these settings. %s"),
			FunctionName, *Graph->GetPathName(), Targets.Num(), *DescribeExportNodes(ExportNodes)));
		return Result;
	}

	// Checked before waiting for an execution, so a bad destination is reported straight away.
	if (!CheckExportTargets(Targets, bOverwriteExisting, Error))
	{
		Result->SetError(FString::Printf(TEXT("%s: %s Nothing was exported."), FunctionName, *Error));
		return Result;
	}

	const FPVEGraphExecution* Execution = GraphExecutions.Find(Graph);
	if (!Execution)
	{
		Result->SetError(FString::Printf(TEXT("%s: '%s' has no execution to export from. Call ExecuteGraph first."), FunctionName, *Graph->GetPathName()));
		return Result;
	}
	if (!Execution->PendingResult && Execution->bIsOutOfDate)
	{
		Result->SetError(FString::Printf(TEXT("%s: '%s' changed after its latest execution. Call ExecuteGraph again first."), FunctionName, *Graph->GetPathName()));
		return Result;
	}

	FPVEGraphExport& NewExport = GraphExports.Add(Graph);
	NewExport.PendingResult = Result;
	for (const FExportTarget& Target : Targets)
	{
		NewExport.NodeNames.Add(Target.NodeName);
	}
	if (SettingsOverride)
	{
		NewExport.SettingsOverride = *SettingsOverride;
		NewExport.bHasSettingsOverride = true;
	}
	NewExport.bSave = bSave;
	NewExport.bOverwriteExisting = bOverwriteExisting;
	NewExport.bIsWaitingForExecution = Execution->PendingResult != nullptr;

	// Exports advance one node per tick. The ticker also polls the caller's cancellation token while an export waits.
	if (!ExportTicker.IsValid())
	{
		ExportTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			return TickExports();
		}));
	}

	if (!NewExport.bIsWaitingForExecution && !BeginExportingNodes(Graph, Error))
	{
		FinishExport(Graph, FString::Printf(TEXT("couldn't start: %s"), *Error));
	}
	return Result;
}

bool UProceduralVegetationEditorSubsystem::BeginExportingNodes(UProceduralVegetationGraph* Graph, FString& OutError)
{
	using namespace PV::Export::Internal;

	FPVEGraphExport& Export = GraphExports.FindChecked(Graph);
	const FPVEGraphExecution* Execution = GraphExecutions.Find(Graph);
	UPCGDefaultExecutionSource* ExecutionSource = Execution ? Execution->ExecutionSource.Get() : nullptr;
	if (!ExecutionSource)
	{
		OutError = TEXT("the graph's execution is gone. Call ExecuteGraph again");
		return false;
	}
	if (Execution->bIsOutOfDate)
	{
		OutError = TEXT("the graph changed after its latest execution. Call ExecuteGraph again");
		return false;
	}

	const TArray<UPCGNode*> ExportNodes = GetExportNodes(*Graph);
	TArray<FExportTarget> Targets;
	TArray<TObjectPtr<UPVExportEntry>> Entries;
	for (const FString& NodeName : Export.NodeNames)
	{
		UPCGNode* const* FoundNode = ExportNodes.FindByPredicate([&NodeName](const UPCGNode* Node)
		{
			return Node->GetName() == NodeName;
		});
		if (!FoundNode)
		{
			OutError = FString::Printf(TEXT("Export node '%s' was removed while the export waited for the execution"), *NodeName);
			return false;
		}

		const UPVMeshData* MeshData = FindExportNodeMesh(*ExecutionSource, **FoundNode);
		if (!MeshData)
		{
			OutError = FString::Printf(TEXT("Export node '%s' got no mesh in the latest execution. Check what's connected to it and the execution's messages"), *NodeName);
			return false;
		}

		// Built like FPVEditor::OnExport builds it. The entry shares the mesh data with the kept execution rather than copying it.
		const TSharedPtr<FManagedArrayCollection>& Collection = MeshData->GetSharedCollection();
		if (!Collection)
		{
			OutError = FString::Printf(TEXT("Export node '%s' got mesh data with no geometry in the latest execution. Execute the graph again and retry"), *NodeName);
			return false;
		}
		const bool bHasFoliage = Collection->HasGroup(PV::GroupNames::FoliageGroup);
		UPVExportEntry* Entry = NewObject<UPVExportEntry>(GetTransientPackage());
		Entry->Initialize(Collection, *FoundNode, /*InIsNodeSelected=*/false, bHasFoliage);

		// A copy, so edits to the node during the export don't change what passed the checks.
		UPVExportSettings* SettingsCopy = NewObject<UPVExportSettings>(GetTransientPackage());
		SettingsCopy->ExportSettings = Export.bHasSettingsOverride ? Export.SettingsOverride : Entry->Settings->ExportSettings;
		Entry->Settings = SettingsCopy;

		Targets.Add({ NodeName, SettingsCopy->ExportSettings });
		Entries.Add(Entry);
	}

	// Checked again: destinations and assets can change while an export waits.
	if (!CheckExportTargets(Targets, Export.bOverwriteExisting, OutError))
	{
		return false;
	}

	Export.bIsWaitingForExecution = false;
	Export.Entries = MoveTemp(Entries);
	return true;
}

void UProceduralVegetationEditorSubsystem::ResumeWaitingExport(UProceduralVegetationGraph* Graph)
{
	const FPVEGraphExport* Export = GraphExports.Find(Graph);
	if (!Export || !Export->PendingResult || !Export->bIsWaitingForExecution)
	{
		return;
	}

	// A callback on the completed result can start a new execution first; the export then waits for that one instead.
	if (const FPVEGraphExecution* Execution = GraphExecutions.Find(Graph); Execution && Execution->PendingResult)
	{
		return;
	}

	FString Error;
	if (!BeginExportingNodes(Graph, Error))
	{
		FinishExport(Graph, FString::Printf(TEXT("couldn't start: %s"), *Error));
	}
}

bool UProceduralVegetationEditorSubsystem::TickExports()
{
	TArray<TObjectPtr<UProceduralVegetationGraph>> Graphs;
	GraphExports.GetKeys(Graphs);
	for (UProceduralVegetationGraph* Graph : Graphs)
	{
		const FPVEGraphExport* Export = GraphExports.Find(Graph);
		if (!Export || !Export->PendingResult)
		{
			continue;
		}

		if (Export->bStopRequested)
		{
			FinishExport(Graph, Export->StopCause);
		}
		else if (Export->PendingResult->IsCanceled())
		{
			FinishExport(Graph, TEXT("was cancelled by the caller"));
		}
		else if (!Export->bIsWaitingForExecution)
		{
			ExportNextNode(Graph);
		}
	}

	// Checked after exporting, since whoever awaits a finished result may have started another export.
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExport>& GraphExport : GraphExports)
	{
		if (GraphExport.Value.PendingResult)
		{
			return true;
		}
	}

	ExportTicker.Reset();
	return false;
}

void UProceduralVegetationEditorSubsystem::ExportNextNode(UProceduralVegetationGraph* Graph)
{
	using namespace PV::Export::Internal;

	FPVEGraphExport* Export = GraphExports.Find(Graph);
	const int32 EntryIndex = Export->Result.Nodes.Num();

	// Held here because the export below can run other code (its progress window ticks Slate), which can change GraphExports.
	const TStrongObjectPtr<UPVExportEntry> Entry(Export->Entries[EntryIndex]);
	const TWeakObjectPtr<UPVEExportAsyncResult> WeakResult = Export->PendingResult;
	const FPVExportParams& Params = Entry->Settings->ExportSettings;

	FPVEExportedNode NodeResult;
	NodeResult.NodeName = Export->NodeNames[EntryIndex];

	// Assets can appear at the destination between frames.
	FString Error;
	if (!CheckOverwrite({ NodeResult.NodeName, Params }, Export->bOverwriteExisting, Error))
	{
		NodeResult.Status = TEXT("Failed");
		NodeResult.Message = Error;
		Export->Result.Nodes.Add(MoveTemp(NodeResult));
		FinishExport(Graph);
		return;
	}

	NodeResult.Warnings = GatherNaniteWarnings(Params, GetNaniteExportSupport(), Entry->bExportFoliage);

	// The progress window and cancel check of the editor's Export (FPVExporter::Export).
	FScopedSlowTask SlowTask(1.f, FText::Format(LOCTEXT("ExportingNode", "Exporting \"{0}\" ..."), FText::FromName(Params.MeshName)));
	{
		// Opening the window ticks Slate, which can run other code, as the export below can.
		TGuardValue<bool> DialogGuard(bIsExportingNode, true);
		SlowTask.MakeDialog(/*bShowCancelButton=*/true);
	}
	float PreviousProgress = 0.f;
	const auto OnStatusUpdated = [this, Graph, WeakResult, &SlowTask, &PreviousProgress](const FText& Stage, const float Progress) -> bool
	{
		const float WorkThisFrame = Progress - PreviousProgress;
		PreviousProgress = Progress;
		SlowTask.FrameMessage = Stage;
		SlowTask.CompletedWork = Progress;
		SlowTask.CurrentFrameScope = FMath::Min(SlowTask.TotalAmountOfWork - SlowTask.CompletedWork, WorkThisFrame);
		SlowTask.ForceRefresh();

		const FPVEGraphExport* CurrentExport = GraphExports.Find(Graph);
		return !SlowTask.ShouldCancel() && CurrentExport && !CurrentExport->bStopRequested && WeakResult.IsValid() && !WeakResult->IsCanceled();
	};

	TArray<FString> CreatedPackageNames;
	TArray<FString> PartPackageNames;
	TArray<FString> LoggedErrors;
	TArray<FString> LoggedWarnings;
	PV::Export::EExportResult ExportResult;
	bool bCancelledInWindow = false;
	{
		FExportErrorCapture ErrorCapture;
		TGuardValue<bool> ExportingNodeGuard(bIsExportingNode, true);
		const TSet<FString> DirtyMeshPackageNamesBefore = UE::ProceduralVegetationEditor::SubsystemPrivate::GetDirtyMeshPackageNames();
		ExportResult = PV::Export::ExportCollectionAsMesh(
			Cast<UProceduralVegetation>(Graph->GetOuter()), *Entry->OutputCollection, TObjectPtr<UPVExportEntry>(Entry.Get()), CreatedPackageNames, OnStatusUpdated);
		for (const FString& PackageName : UE::ProceduralVegetationEditor::SubsystemPrivate::GetDirtyMeshPackageNames())
		{
			if (!DirtyMeshPackageNamesBefore.Contains(PackageName) && !CreatedPackageNames.Contains(PackageName))
			{
				PartPackageNames.Add(PackageName);
			}
		}
		LoggedErrors = MoveTemp(ErrorCapture.Errors);
		LoggedWarnings = MoveTemp(ErrorCapture.Warnings);
		// Inside the guard: ShouldCancel ticks Slate too.
		bCancelledInWindow = SlowTask.ShouldCancel();
	}

	// Found again: other code may have changed GraphExports. Only FinishExport removes the entry, and it doesn't run during a node.
	Export = GraphExports.Find(Graph);

	// ExportCollectionAsMesh also returns Cancelled when building the mesh fails, so it means cancelled only if a cancel was asked for.
	// A cancel asked for while the node ran stops the export even when the node finished, as CancelExport promises.
	// Each node opens its own progress window, so a cancel from this one would otherwise be lost.
	const bool bCancelledByCaller = WeakResult.IsValid() && WeakResult->IsCanceled();
	const bool bCancelRequested = Export->bStopRequested || bCancelledByCaller || bCancelledInWindow;
	const PV::Export::EExportResult NodeOutcome = (ExportResult == PV::Export::EExportResult::Cancelled && !bCancelRequested)
		? PV::Export::EExportResult::Fail
		: ExportResult;

	switch (NodeOutcome)
	{
	case PV::Export::EExportResult::Success:
		NodeResult.Status = TEXT("Exported");
		for (const FString& PackageName : CreatedPackageNames)
		{
			NodeResult.CreatedAssets.Add(FString::Printf(TEXT("%s.%s"), *PackageName, *FPackageName::GetShortName(PackageName)));
		}
		Export->CreatedPackageNames.Append(CreatedPackageNames);
		NodeResult.Warnings.Append(LoggedErrors);
		NodeResult.Warnings.Append(LoggedWarnings);
		if (!PartPackageNames.IsEmpty())
		{
			NodeResult.Warnings.Add(FString::Printf(TEXT("The exported mesh uses Nanite foliage part meshes that the export created or rebuilt next to the foliage meshes they come from: %s. They aren't in CreatedAssets."),
				*FString::Join(PartPackageNames, TEXT(", "))));
			for (const FString& PackageName : PartPackageNames)
			{
				Export->PartPackageNames.AddUnique(PackageName);
			}
		}
		break;
	case PV::Export::EExportResult::Skipped:
		NodeResult.Status = TEXT("Skipped");
		NodeResult.Message = TEXT("An asset already exists at the destination and the node's Asset Replace Policy is Ignore, so the existing asset was kept.");
		break;
	case PV::Export::EExportResult::Cancelled:
		NodeResult.Status = TEXT("Cancelled");
		NodeResult.Message = TEXT("The export was cancelled while this node was exporting. Its partly written assets were removed.");
		break;
	default:
		NodeResult.Status = TEXT("Failed");
		LoggedErrors.Append(LoggedWarnings);
		NodeResult.Message = LoggedErrors.IsEmpty()
			? TEXT("PVE couldn't export this node, and its export logged no reason. Check the node's settings and destination.")
			: FString::Join(LoggedErrors, TEXT("\n"));
		break;
	}
	Export->Result.Nodes.Add(MoveTemp(NodeResult));

	if (NodeOutcome == PV::Export::EExportResult::Fail)
	{
		FinishExport(Graph);
	}
	else if (bCancelRequested)
	{
		const FString StopCause = Export->bStopRequested ? Export->StopCause
			: bCancelledByCaller ? FString(TEXT("was cancelled by the caller"))
			: FString(TEXT("was cancelled from the progress window"));
		FinishExport(Graph, StopCause);
	}
	else if (Export->Result.Nodes.Num() == Export->Entries.Num())
	{
		FinishExport(Graph);
	}
}

void UProceduralVegetationEditorSubsystem::FinishExport(UProceduralVegetationGraph* Graph, const FString& StopCause, bool bCanSave)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FPVEGraphExport* Export = GraphExports.Find(Graph);
	if (!Export || !Export->PendingResult)
	{
		return;
	}

	const bool bStopped = !StopCause.IsEmpty();
	const FString Error = bStopped ? DescribeExportStop(*Graph, *Export, StopCause) : FString();

	const FString NotExportedMessage = bStopped
		? FString::Printf(TEXT("Not exported: the export %s first."), *StopCause)
		: FString(TEXT("Not exported: the export stopped at an earlier node that failed."));
	for (int32 NodeIndex = Export->Result.Nodes.Num(); NodeIndex < Export->NodeNames.Num(); ++NodeIndex)
	{
		FPVEExportedNode& NotExported = Export->Result.Nodes.AddDefaulted_GetRef();
		NotExported.NodeName = Export->NodeNames[NodeIndex];
		NotExported.Status = TEXT("NotExported");
		NotExported.Message = NotExportedMessage;
	}

	bool bSaveFailed = false;
	TArray<FString> UnsavedPartPackageNames;
	if (!Export->CreatedPackageNames.IsEmpty())
	{
		if (!bCanSave)
		{
			bSaveFailed = Export->bSave;
		}
		else
		{
			// Copied first: waiting for the builds opens a progress window that ticks Slate, which can run other code
			// that changes GraphExports or this export. The export is found again once that's over.
			const bool bSave = Export->bSave;
			const TArray<FString> CreatedPackageNames = Export->CreatedPackageNames;
			const TArray<FString> PartPackageNames = Export->PartPackageNames;

			// As the editor's Export does, so the assets are complete before they're saved or used.
			FStaticMeshCompilingManager::Get().FinishAllCompilation();
			FSkinnedAssetCompilingManager::Get().FinishAllCompilation();

			if (bSave)
			{
				TArray<UObject*> CreatedAssets;
				for (const FString& PackageName : CreatedPackageNames)
				{
					if (UPackage* Package = FindPackage(nullptr, *PackageName))
					{
						if (UObject* CreatedAsset = Package->FindAssetInPackage())
						{
							CreatedAssets.Add(CreatedAsset);
						}
					}
				}
				UEditorAssetSubsystem* EditorAssetSubsystem = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
				bSaveFailed = !EditorAssetSubsystem || !EditorAssetSubsystem->SaveLoadedAssets(CreatedAssets, /*bOnlyIfIsDirty=*/false);

				// The saved meshes need their Nanite foliage part meshes on disk too. Only those the export may write to
				// are saved; copies of the samples keep theirs in PVE's own content, which is left to the caller.
				TArray<UObject*> PartAssets;
				for (const FString& PackageName : PartPackageNames)
				{
					FString Reason;
					UPackage* Package = FindPackage(nullptr, *PackageName);
					UObject* PartAsset = Package ? Package->FindAssetInPackage() : nullptr;
					if (PartAsset && !bSaveFailed && PV::Export::Internal::CanExportTo(FPackageName::GetLongPackagePath(PackageName), Reason))
					{
						PartAssets.Add(PartAsset);
					}
					else
					{
						UnsavedPartPackageNames.Add(PackageName);
					}
				}
				if (!PartAssets.IsEmpty() && !EditorAssetSubsystem->SaveLoadedAssets(PartAssets, /*bOnlyIfIsDirty=*/false))
				{
					for (const UObject* PartAsset : PartAssets)
					{
						UnsavedPartPackageNames.Add(PartAsset->GetPackage()->GetName());
					}
				}
			}
		}
	}
	// Waiting for the builds and saving can run other code, which can finish this export first or change GraphExports.
	Export = GraphExports.Find(Graph);
	if (!Export || !Export->PendingResult)
	{
		return;
	}
	if (bSaveFailed)
	{
		Export->Result.Warnings.Add(TEXT("The created assets weren't saved (saving isn't allowed while playing in the editor or while it closes). They're still in memory; save them later."));
	}
	if (!UnsavedPartPackageNames.IsEmpty())
	{
		Export->Result.Warnings.Add(FString::Printf(TEXT("The saved meshes use Nanite foliage part meshes that weren't saved: %s. Save them too (e.g. File > Save All), or the saved meshes' Nanite foliage breaks once the editor restarts."),
			*FString::Join(UnsavedPartPackageNames, TEXT(", "))));
	}

	const bool bAllNodesDone = Algo::AllOf(Export->Result.Nodes, [](const FPVEExportedNode& Node)
	{
		return Node.Status == TEXT("Exported") || Node.Status == TEXT("Skipped");
	});
	Export->Result.bSucceeded = !bStopped && !bSaveFailed && bAllNodesDone;
	Export->bHasResult = true;
	Export->Entries.Reset();
	Export->CreatedPackageNames.Reset();
	Export->PartPackageNames.Reset();
	Export->bIsWaitingForExecution = false;
	Export->bStopRequested = false;

	UPVEExportAsyncResult* Result = Export->PendingResult;
	Export->PendingResult = nullptr;
	const FPVEExportResult Value = Export->Result;
	if (Export->bForgetWhenFinished)
	{
		GraphExports.Remove(Graph);
	}

	// Completed last: whoever awaits the result may start another export of the graph straight away.
	if (!Result->bIsComplete)
	{
		if (bStopped)
		{
			Result->SetError(Error);
		}
		else
		{
			Result->SetValue(Value);
		}
	}
}

void UProceduralVegetationEditorSubsystem::StopExport(UProceduralVegetationGraph* Graph, const FString& StopCause, bool bForget)
{
	FPVEGraphExport* Export = GraphExports.Find(Graph);
	if (!Export)
	{
		return;
	}

	if (!Export->PendingResult)
	{
		if (bForget)
		{
			GraphExports.Remove(Graph);
		}
		return;
	}

	Export->bForgetWhenFinished |= bForget;

	// PVE's export is running further up the stack: it stops at its next progress step, and the ticker finishes the export.
	if (bIsExportingNode)
	{
		Export->bStopRequested = true;
		Export->StopCause = StopCause;
		return;
	}

	FinishExport(Graph, StopCause);
}

bool UProceduralVegetationEditorSubsystem::CancelExport(UObject* GraphOrAsset)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FString Error;
	UProceduralVegetationGraph* Graph = ResolveExecutableGraph(TEXT("CancelExport"), GraphOrAsset, Error);
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return false;
	}

	const FPVEGraphExport* Export = GraphExports.Find(Graph);
	if (!Export || !Export->PendingResult)
	{
		return false;
	}

	StopExport(Graph, TEXT("was cancelled"), /*bForget=*/false);
	return true;
}

FPVEExportState UProceduralVegetationEditorSubsystem::GetExportState(UObject* GraphOrAsset) const
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	FPVEExportState State;
	FString Error;
	UProceduralVegetationGraph* Graph = ResolveExecutableGraph(TEXT("GetExportState"), GraphOrAsset, Error);
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return State;
	}

	if (const FPVEGraphExport* Export = GraphExports.Find(Graph))
	{
		const bool bIsActive = Export->PendingResult != nullptr;
		State.bIsWaitingForExecution = bIsActive && Export->bIsWaitingForExecution;
		State.bIsExporting = bIsActive && !Export->bIsWaitingForExecution;
		State.NumNodes = Export->NodeNames.Num();
		State.NumNodesDone = Export->Result.Nodes.Num();
		if (State.bIsExporting && Export->NodeNames.IsValidIndex(State.NumNodesDone))
		{
			State.CurrentNode = Export->NodeNames[State.NumNodesDone];
		}
		State.bHasResult = !bIsActive && Export->bHasResult;
		if (State.bHasResult)
		{
			State.Result = Export->Result;
		}
	}
	return State;
}

void UProceduralVegetationEditorSubsystem::OnPCGSourceGenerationDone(IPCGBaseSubsystem* PCGSubsystem, IPCGGraphExecutionSource* ExecutionSource, EPCGGenerationStatus Status)
{
	using namespace UE::ProceduralVegetationEditor::SubsystemPrivate;

	// PCG reports every execution in the editor here; only the ones ExecuteGraph started are handled.
	UPCGDefaultExecutionSource* DefaultExecutionSource = Cast<UPCGDefaultExecutionSource>(ExecutionSource);
	if (!DefaultExecutionSource)
	{
		return;
	}

	UProceduralVegetationGraph* Graph = nullptr;
	FPVEGraphExecution* Execution = nullptr;
	for (TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExecution>& GraphExecution : GraphExecutions)
	{
		if (GraphExecution.Value.ExecutionSource == DefaultExecutionSource)
		{
			Graph = GraphExecution.Key;
			Execution = &GraphExecution.Value;
			break;
		}
	}

	if (!Execution || !Execution->PendingResult)
	{
		return;
	}

	UPVEExecutionAsyncResult* Result = Execution->PendingResult;
	Execution->PendingResult = nullptr;

	if (Status == EPCGGenerationStatus::Completed)
	{
		bool bHasErrors = false;
		FPVEExecutionResult Value;
		Value.Messages = GatherExecutionMessages(*DefaultExecutionSource, bHasErrors);
		Value.bIsOutOfDate = Execution->bIsOutOfDate;
		if (Value.bIsOutOfDate)
		{
			FPVEExecutionMessage& Message = Value.Messages.AddDefaulted_GetRef();
			Message.Severity = ::ToString(ELogVerbosity::Warning);
			Message.Message = TEXT("The graph changed while it was executing, so this result is out of date. Execute it again.");
		}
		Value.bSucceeded = !bHasErrors && !Value.bIsOutOfDate;
		Result->SetValue(MoveTemp(Value));
		ResumeWaitingExport(Graph);
		return;
	}

	// Cancellations never get here: ReleaseExecution forgets an execution before cancelling it.
	bool bHasErrors = false;
	FString Details;
	for (const FPVEExecutionMessage& Message : GatherExecutionMessages(*DefaultExecutionSource, bHasErrors))
	{
		Details += FString::Printf(TEXT("\n%s %s: %s"), *Message.Severity, *Message.NodeName, *Message.Message);
	}
	const FString Error = FString::Printf(TEXT("ExecuteGraph: The execution of '%s' stopped before finishing.%s"), *GetPathNameSafe(Graph), *Details);

	// A stopped execution's outputs are incomplete, so it isn't kept. Released before completing the result,
	// in case whoever awaits it starts a new execution of the same graph straight away.
	ReleaseExecution(Graph);
	Result->SetError(Error);
}

void UProceduralVegetationEditorSubsystem::OnExecutedGraphChanged(UPCGGraphInterface* Graph, EPCGChangeType ChangeType)
{
	// The same changes UPCGDefaultExecutionSource::OnGraphChanged ignores before re-executing.
	if (ChangeType == EPCGChangeType::None || ChangeType == EPCGChangeType::Cosmetic || ChangeType == EPCGChangeType::GraphCustomization)
	{
		return;
	}

	if (FPVEGraphExecution* Execution = GraphExecutions.Find(Cast<UProceduralVegetationGraph>(Graph)))
	{
		Execution->bIsOutOfDate = true;
	}
}

void UProceduralVegetationEditorSubsystem::OnAssetsPreDelete(const TArray<UObject*>& Assets)
{
	// A kept execution or export references its graph, which would make the delete dialog report the asset as in use. This
	// runs before the delete is confirmed, so a cancelled delete also loses the kept results. It has to: the delete
	// dialog checks for references right after this event. Exports are stopped first, so they report why rather than
	// failing on the released execution.
	TArray<UProceduralVegetationGraph*> GraphsToStop;
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExport>& GraphExport : GraphExports)
	{
		if (GraphExport.Key && Assets.Contains(GraphExport.Key->GetOuter()))
		{
			GraphsToStop.Add(GraphExport.Key);
		}
	}
	for (UProceduralVegetationGraph* Graph : GraphsToStop)
	{
		StopExport(Graph, TEXT("was stopped because a delete of the asset started"), /*bForget=*/true);
	}

	TArray<UProceduralVegetationGraph*> GraphsToRelease;
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExecution>& GraphExecution : GraphExecutions)
	{
		if (GraphExecution.Key && Assets.Contains(GraphExecution.Key->GetOuter()))
		{
			GraphsToRelease.Add(GraphExecution.Key);
		}
	}

	for (UProceduralVegetationGraph* Graph : GraphsToRelease)
	{
		ReleaseExecution(Graph);
	}
}

void UProceduralVegetationEditorSubsystem::OnPackageReloaded(EPackageReloadPhase Phase, FPackageReloadedEvent* Event)
{
	// Released before fix-up, while the map keys still point at the old graphs: fix-up repoints them in place without
	// rehashing the map, and the change listeners would stay on the old graphs.
	if (Phase != EPackageReloadPhase::PrePackageFixup || !Event)
	{
		return;
	}

	TArray<UProceduralVegetationGraph*> GraphsToStop;
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExport>& GraphExport : GraphExports)
	{
		if (GraphExport.Key && GraphExport.Key->GetPackage() == Event->GetOldPackage())
		{
			GraphsToStop.Add(GraphExport.Key);
		}
	}
	for (UProceduralVegetationGraph* Graph : GraphsToStop)
	{
		StopExport(Graph, TEXT("was stopped because the asset was reloaded"), /*bForget=*/true);
	}

	TArray<UProceduralVegetationGraph*> GraphsToRelease;
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExecution>& GraphExecution : GraphExecutions)
	{
		if (GraphExecution.Key && GraphExecution.Key->GetPackage() == Event->GetOldPackage())
		{
			GraphsToRelease.Add(GraphExecution.Key);
		}
	}

	for (UProceduralVegetationGraph* Graph : GraphsToRelease)
	{
		ReleaseExecution(Graph);
	}
}

bool UProceduralVegetationEditorSubsystem::ReleaseCancelledExecutions()
{
	TArray<UProceduralVegetationGraph*> CancelledGraphs;
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExecution>& GraphExecution : GraphExecutions)
	{
		if (GraphExecution.Value.PendingResult && GraphExecution.Value.PendingResult->IsCanceled())
		{
			CancelledGraphs.Add(GraphExecution.Key);
		}
	}

	for (UProceduralVegetationGraph* Graph : CancelledGraphs)
	{
		ReleaseExecution(Graph);
	}

	// Checked after releasing, since whoever awaits a cancelled result may have started a new execution meanwhile.
	for (const TPair<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExecution>& GraphExecution : GraphExecutions)
	{
		if (GraphExecution.Value.PendingResult)
		{
			return true;
		}
	}

	CancellationTicker.Reset();
	return false;
}

#undef LOCTEXT_NAMESPACE
