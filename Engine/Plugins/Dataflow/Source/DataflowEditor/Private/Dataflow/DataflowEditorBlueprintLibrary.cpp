// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowEditorBlueprintLibrary.h"

#include "Dataflow/AssetDefinition_DataflowAsset.h"
#include "Dataflow/DataflowObjectInterface.h"
#include "Dataflow/DataflowAssetEditUtils.h"
#include "Dataflow/DataflowEdNode.h"
#include "Dataflow/DataflowEditor.h"
#include "Dataflow/DataflowInstance.h"
#include "Dataflow/DataflowScriptingSubsystem.h"
#include "Dataflow/DataflowSubGraph.h"
#include "Editor.h"

#include "HAL/PlatformApplicationMisc.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowEditorBlueprintLibrary)

namespace UE::Dataflow::EditorBlueprintLibrary::Private
{
	UDataflowScriptingSubsystem* GetScripting()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UDataflowScriptingSubsystem>() : nullptr;
	}

	/** The path UDataflowScriptingSubsystem takes for a node: its name, prefixed with its sub-graph's if it is in one */
	FString GetNodePath(const UDataflow* Dataflow, FName NodeName)
	{
		const TSharedPtr<const UE::Dataflow::FGraph> Graph = Dataflow->GetDataflow();
		const TSharedPtr<const FDataflowNode> Node = Graph ? Graph->FindBaseNode(NodeName) : nullptr;
		const UDataflowEdNode* EdNode = Node ? Dataflow->FindEdNodeByDataflowNodeGuid(Node->GetGuid()).Get() : nullptr;
		const UDataflowSubGraph* SubGraph = EdNode ? Cast<UDataflowSubGraph>(EdNode->GetGraph()) : nullptr;
		return SubGraph ? SubGraph->GetName() / NodeName.ToString() : NodeName.ToString();
	}
}

FName UDataflowEditorBlueprintLibrary::AddDataflowNode(UDataflow* Dataflow, FName NodeTypeName, FName BaseName, FVector2D Location)
{
	using namespace UE::Dataflow::EditorBlueprintLibrary::Private;

	UDataflowScriptingSubsystem* Scripting = GetScripting();
	if (!Dataflow || !Scripting)
	{
		return NAME_None;
	}
	const FDataflowNodeInfo Node = Scripting->AddNode(Dataflow, FString(), NodeTypeName.ToString(), BaseName.IsNone() ? FString() : BaseName.ToString(), Location);
	return Node.Path.IsEmpty() ? NAME_None : FName(*Node.Name);
}

bool UDataflowEditorBlueprintLibrary::ConnectDataflowNodes(UDataflow* Dataflow, FName FromNodeName, FName OutputName, FName ToNodeName, FName InputName)
{
	using namespace UE::Dataflow::EditorBlueprintLibrary::Private;

	UDataflowScriptingSubsystem* Scripting = GetScripting();
	if (!Dataflow || !Scripting)
	{
		return false;
	}
	const FString ToNodePath = GetNodePath(Dataflow, ToNodeName);
	const FString OutputPinPath = GetNodePath(Dataflow, FromNodeName) + TEXT(".") + OutputName.ToString();
	const FString InputPinPath = ToNodePath + TEXT(".") + InputName.ToString();
	auto GetInputLinks = [Scripting, Dataflow, &ToNodePath, &InputPinPath]()
	{
		const TArray<FDataflowPinInfo> Pins = Scripting->GetNodeInfo(Dataflow, ToNodePath).Pins;
		const FDataflowPinInfo* InputPin = Pins.FindByPredicate([&InputPinPath](const FDataflowPinInfo& Pin) { return Pin.Path == InputPinPath && Pin.Direction == TEXT("Input"); });
		return InputPin ? InputPin->LinkedPinPaths : TArray<FString>();
	};

	// A failed link leaves the input's previous link, if any, in place.
	const TArray<FString> LinksBefore = GetInputLinks();
	Scripting->AddLink(Dataflow, OutputPinPath, InputPinPath);
	const TArray<FString> LinksAfter = GetInputLinks();

	// Linked directly, or through the conversion node the link can add
	return LinksAfter.Contains(OutputPinPath) || (!LinksAfter.IsEmpty() && LinksAfter != LinksBefore);
}

bool UDataflowEditorBlueprintLibrary::AddDataflowFromClipboardContent(UDataflow* Dataflow, const FString& ClipboardContent, FVector2D Location)
{
	bool bSuccess = false;
	if (Dataflow)
	{
		FPlatformApplicationMisc::ClipboardCopy(*ClipboardContent);
		TArray<UEdGraphNode*> PastedNodes;
		UE::Dataflow::FEditAssetUtils::PasteNodesFromClipboard(Dataflow, Location, PastedNodes);
		bSuccess = (PastedNodes.Num() > 0);
	}
	return bSuccess;
}

bool UDataflowEditorBlueprintLibrary::SetDataflowNodeProperty(UDataflow* Dataflow, FName NodeName, FName PropertyName, FString Propertyvalue)
{
	using namespace UE::Dataflow::EditorBlueprintLibrary::Private;

	UDataflowScriptingSubsystem* Scripting = GetScripting();
	if (!Dataflow || !Scripting)
	{
		return false;
	}
	return !Scripting->SetNodeProperties(Dataflow, GetNodePath(Dataflow, NodeName), { { PropertyName.ToString(), Propertyvalue } }).Path.IsEmpty();
}

bool UDataflowEditorBlueprintLibrary::SetDataflowFromTemplate(UDataflow* DataflowTemplate, UObject* Asset)
{
	using namespace UE::Dataflow::EditorBlueprintLibrary::Private;

	if (!Asset)
	{
		UE_LOGF(LogDataflowEditor, Warning, "UDataflowEditorBlueprintLibrary::AddDataflowFromTemplate : Asset is null");
		return false;
	}
	if (!DataflowTemplate)
	{
		UE_LOGF(LogDataflowEditor, Warning, "UDataflowEditorBlueprintLibrary::AddDataflowFromTemplate : DataflowTemplate is null");
		return false;
	}
	UDataflowScriptingSubsystem* Scripting = GetScripting();
	return Scripting && Scripting->SetDataflowFromTemplate(Asset, DataflowTemplate->GetPathName());
}

UObject* UDataflowEditorBlueprintLibrary::CreateDataflowDerivedAsset(UObject* SourceAsset, const FString& DestinationPackagePath)
{
	if (!SourceAsset)
	{
		UE_LOGF(LogDataflowEditor, Error, "CreateDataflowDerivedAsset: SourceAsset is null.");
		return nullptr;
	}

	// Accept either "/Game/Foo/Asset" or "/Game/Foo/Asset.Asset" and normalize to a package name.
	const FString NewPackageName = FPackageName::ObjectPathToPackageName(DestinationPackagePath);
	FText ValidationError;
	if (!FPackageName::IsValidLongPackageName(NewPackageName, /*bIncludeReadOnlyRoots*/ false, &ValidationError))
	{
		UE_LOGF(LogDataflowEditor, Error, "CreateDataflowDerivedAsset: '%ls' is not a valid destination package path: %ls",
			*DestinationPackagePath, *ValidationError.ToString());
		return nullptr;
	}

	// Refuse to clobber an existing asset (matches the interactive Save-As dialog's Disallow policy).
	if (FindPackage(nullptr, *NewPackageName) || FPackageName::DoesPackageExist(NewPackageName))
	{
		UE_LOGF(LogDataflowEditor, Error, "CreateDataflowDerivedAsset: package '%ls' already exists.", *NewPackageName);
		return nullptr;
	}

	UPackage* const NewPackage = CreatePackage(*NewPackageName);
	if (!NewPackage)
	{
		UE_LOGF(LogDataflowEditor, Error, "CreateDataflowDerivedAsset: failed to create package '%ls'.", *NewPackageName);
		return nullptr;
	}

	const FName NewAssetName(FPackageName::GetLongPackageAssetName(NewPackageName));
	UObject* const NewAsset = UE::DataflowAssetDefinitionHelpers::CreateDerivedAsset(SourceAsset, NewPackage, NewAssetName);
	if (!NewAsset)
	{
		UE_LOGF(LogDataflowEditor, Error, "CreateDataflowDerivedAsset: %ls is not the reference asset of its attached Dataflow, or duplication failed.",
			*SourceAsset->GetPathName());
	}
	return NewAsset;
}

bool UDataflowEditorBlueprintLibrary::SetAsDataflowReferenceAsset(UObject* Asset)
{
	if (!Asset)
	{
		UE_LOGF(LogDataflowEditor, Error, "SetAsDataflowReferenceAsset: Asset is null.");
		return false;
	}

	if (!UE::DataflowAssetDefinitionHelpers::SetAsDataflowReferenceAsset(Asset))
	{
		UE_LOGF(LogDataflowEditor, Error, "SetAsDataflowReferenceAsset: %ls has no Dataflow assigned.", *Asset->GetPathName());
		return false;
	}
	return true;
}











