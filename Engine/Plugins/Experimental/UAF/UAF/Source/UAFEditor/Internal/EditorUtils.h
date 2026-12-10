// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Param/ParamType.h"
#include "EdGraphSchema_K2.h"
#include "IWorkspaceEditor.h"
#include "Templates/Function.h"

struct FAnimNextVariableBindingData;
class UUAFSystem;
class UUAFRigVMAssetEditorData;
struct FAnimNextParamType;
class URigVMController;
class URigVMLibraryNode;
struct FAnimNextWorkspaceAssetRegistryExports;
class SWidget;
class URigVMUnitNode;
struct FRigVMFunction;
struct FGraphContextMenuBuilder;

struct FAnimNextAssetRegistryExports;
class UAnimNextVariableEntry;

namespace UE::PropertyViewer
{
	struct FFieldColorSettings;
}

namespace UE::UAF::Editor
{

struct FUtils
{
	static UAFEDITOR_API FName ValidateName(const UObject* InObject, const FString& InName);

	static UAFEDITOR_API void GetAllEntryNames(const UUAFRigVMAssetEditorData* InEditorData, TSet<FName>& OutNames);

	static UAFEDITOR_API FAnimNextParamType GetParameterTypeFromMetaData(const FStringView& InStringView);

	// Blueprint-based display name for a value type
	static UAFEDITOR_API FText GetFriendlyTypeName(const FAnimNextParamType& InType);

	// Property viewer icon colors that match the graph pin type colors.
	// The property viewer's own default colors differ for some types, such as bools.
	static UE::PropertyViewer::FFieldColorSettings GetPinTypeFieldColorSettings();

	// Recursively traverse InStruct properties to find a compatible one, using InIsPropertyTypeCompatible
	static UAFEDITOR_API bool FindCompatibleStructProperty(const UStruct* InStruct, TFunctionRef<bool(const FAnimNextParamType&)> InIsPropertyTypeCompatible);

	static UAFEDITOR_API void GetFilteredVariableTypeTree(TArray<TSharedPtr<UEdGraphSchema_K2::FPinTypeTreeInfo>>& TypeTree, ETypeTreeFilter TypeTreeFilter);

	static UAFEDITOR_API bool IsValidParameterNameString(FStringView InStringView, FText& OutErrorText);

	static UAFEDITOR_API bool IsValidParameterName(const FName InName, FText& OutErrorText);
	
	static UAFEDITOR_API bool IsValidParameterNameForEntry(const UAnimNextVariableEntry* Entry, const FText& InNewName, FText& OutErrorText);

	static UAFEDITOR_API bool AddSchemaRigUnitAction(const TSubclassOf<URigVMUnitNode>& UnitNodeClass, UScriptStruct* Struct, const FRigVMFunction& Function, FGraphContextMenuBuilder& InContexMenuBuilder);

	static UAFEDITOR_API void GetRigUnitStructMetadata(const UScriptStruct* Struct, FString& OutCategoryMetadata, FString& OutDisplayNameMetadata, FString& OutMenuDescSuffixMetadata);

	static UAFEDITOR_API bool OpenFunctionInWorkspace(const TSharedRef<UE::Workspace::IWorkspaceEditor>& WorkspaceEditor, const URigVMLibraryNode* FunctionNode, FDocumentTracker::EOpenDocumentCause OpenCause = FDocumentTracker::NavigatingCurrentDocument);

	static UAFEDITOR_API bool OpenAssetInWorkspace(const TSharedRef<UE::Workspace::IWorkspaceEditor>& WorkspaceEditor, UObject* InAsset, FDocumentTracker::EOpenDocumentCause OpenCause = FDocumentTracker::NavigatingCurrentDocument);
};

}
