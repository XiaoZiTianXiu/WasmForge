// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextRigVMAssetEditorData.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "AnimNextEdGraph.h"
#include "AnimNextEdGraphSchema.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextFunctionReference.h"
#include "BindingPropertyUtils.h"
#include "AnimNextExports.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "PropertyBindingPath.h"
#include "StructUtils/InstancedStruct.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "Variables/UAFVariableScope.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Compilation/AnimNextRigVMAssetCompileContext.h"
#include "Compilation/AnimNextGetFunctionHeaderCompileContext.h"
#include "Compilation/AnimNextGetVariableCompileContext.h"
#include "Compilation/AnimNextGetGraphCompileContext.h"
#include "Compilation/AnimNextProcessGraphCompileContext.h"
#include "Entries/AnimNextRigVMAssetEntry.h"
#include "AnimNextRigVMAssetSchema.h"
#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "AnimNextControllerBase.h"
#include "UAFCompilationScope.h"
#include "RigVMPythonUtils.h"
#include "ScopedTransaction.h"
#include "AssetToolsModule.h"
#include "Factories/Factory.h"
#include "Misc/PackageName.h"
#include "ExternalPackageHelper.h"
#include "IAnimNextRigVMGraphInterface.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "ObjectTools.h"
#include "UncookedOnlyUtils.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAFAssetRegistryDataVersion.h"
#include "Animation/Skeleton.h"
#include "AnimNextRigVMFunctionData.h"
#include "Variables/StructDataCache.h"
#include "DataInterface/AnimNextNativeDataInterface.h"
#include "Variables/AnimNextSharedVariables_EditorData.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextEventGraphEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Graph/RigUnit_AnimNextBeginExecution.h"
#include "Misc/TransactionObjectEvent.h"
#include "Module/AnimNextEventGraphSchema.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/RigVMNotifications.h"
#include "RigVMModel/Nodes/RigVMAggregateNode.h"
#include "RigVMModel/Nodes/RigVMCollapseNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "AnimNextSharedVariableNode.h"
#include "IAnimNextUncookedOnlyModule.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Variables/AnimNextVariableReference.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/UObjectHash.h"
#include "Misc/PackageAccessTracking.h"
#include "Misc/PackageAccessTrackingOps.h"
#include "EdGraph/EdGraph.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "Misc/UObjectToken.h"
#include "UObject/SavePackage.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "Module/UAFMeshTransformComponent.h"
#include "Script/UAFRigVMComponent.h"
#include "String/ParseTokens.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "AnimNextEdGraphNode.h"
#include "WorkspaceNavigation.h"
#include "UAFVariableNavigationRequest.h"
#include "UAFNavigationToken.h"
#include "Logging/TokenizedMessage.h"

#if WITH_EDITOR
#include "FileHelpers.h"
#include "PackageSourceControlHelper.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextRigVMAssetEditorData)

#define LOCTEXT_NAMESPACE "AnimNextRigVMAssetEditorData"

void UUAFRigVMAssetEditorData::BroadcastModified(EAnimNextEditorDataNotifType InType, UObject* InSubject)
{
	using namespace UE::UAF::UncookedOnly;

	if (!IsValid(this))
	{
		return;
	}

	// Modifications here can trigger compilation, so add a scope to catch compile batches
	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(LOCTEXT("ModifiedAssetsJobName", "Modified Assets"), Asset);

	if(!bSuspendEditorDataNotifications)
	{
		ModifiedDelegate.Broadcast(this, InType, InSubject);
	}

	RequestAutoVMRecompilation();
}

void UUAFRigVMAssetEditorData::ReportError(const TCHAR* InMessage)
{
	FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, InMessage, TEXT(""));
}

void UUAFRigVMAssetEditorData::ReconstructAllNodes()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::ReconstructAllNodes);

	// Avoid refreshing EdGraph nodes during cook
	if (UE::GetIsCookerLoadingPackage())
	{
		return;
	}
	
	if (GetRigVMClient()->GetDefaultModel() == nullptr)
	{
		return;
	}

	TArray<URigVMEdGraphNode*> AllNodes;
	GetAllNodesOfClass(AllNodes);

	for (URigVMEdGraphNode* Node : AllNodes)
	{
		Node->SetFlags(RF_Transient);
	}

	for(URigVMEdGraphNode* Node : AllNodes)
	{
		Node->ReconstructNode();
	}

	for (URigVMEdGraphNode* Node : AllNodes)
	{
		Node->ClearFlags(RF_Transient);
	}
}

void UUAFRigVMAssetEditorData::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);

	// Prevent doing this during transactions, as NewObject<UUAFRigVMAssetEditorData> with RF_Transactional will mark _this_ as garbage which breaks assumptions around SetOuterClientHost (reliant on TWeakObjPtr which thus returns nullptr)
	if (!Ar.IsTransacting())
	{
		RigVMClient.SetDefaultSchemaClass(UUAFRigVMAssetSchema::StaticClass());
		RigVMClient.SetOuterClientHost(this, GET_MEMBER_NAME_CHECKED(UUAFRigVMAssetEditorData, RigVMClient));
	}

	Super::Serialize(Ar);

	if (Ar.IsLoading() && Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::AnimNextVariableReferences)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		DefaultInjectionSiteReference = FAnimNextVariableReference(DefaultInjectionSite_DEPRECATED);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (NativeInterface_DEPRECATED)
		{
			NativeInterfaces_DEPRECATED.Add(NativeInterface_DEPRECATED);
			NativeInterface_DEPRECATED = nullptr;
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		bUpgradeDataInterfacesOnLoad = true;
	}
	
	if (Ar.IsLoading() && Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::DeprecateUAFExternalPackages)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (bUsesExternalPackages_DEPRECATED)
		{
			UE_LOGF(LogAnimation, Error, "External packages support for UAF has been deprecated in 5.7, please resave content as non-external packages in 5.6 before upgrading.");
       	}
		// Copy any internal entries to the main entries array and clear out deprecated array
		Entries.Append(InternalEntries_DEPRECATED);
		InternalEntries_DEPRECATED.Empty();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
	
	for (UUAFRigVMAssetEntry* Entry : Entries)
	{
		if (Entry)
		{
		Entry->ConditionalPreload();
	}
}
}

void UUAFRigVMAssetEditorData::Initialize(bool bRecompileVM)
{
	RigVMClient.bDefaultModelCanBeRemoved = true;
	RigVMClient.SetDefaultSchemaClass(UUAFRigVMAssetSchema::StaticClass());
	RigVMClient.SetControllerClass(GetControllerClass());
	RigVMClient.SetOuterClientHost(this, GET_MEMBER_NAME_CHECKED(UUAFRigVMAssetEditorData, RigVMClient));
	RigVMClient.SetExternalModelHost(this);

	URigVMFunctionLibrary* RigVMFunctionLibrary = nullptr;
	{
		TGuardValue<bool> DisableClientNotifs(RigVMClient.bSuspendNotifications, true);
		RigVMFunctionLibrary = RigVMClient.GetOrCreateFunctionLibrary(false);
	}

	ensure(RigVMFunctionLibrary->GetFunctionHostObjectPathDelegate.IsBound());

	if (RigVMClient.GetController(0) == nullptr)
	{
		if(RigVMClient.GetDefaultModel())
		{
			RigVMClient.GetOrCreateController(RigVMClient.GetDefaultModel());
		}

		check(RigVMFunctionLibrary);
		RigVMClient.GetOrCreateController(RigVMFunctionLibrary);

		if (!FunctionLibraryEdGraph)
		{
			FunctionLibraryEdGraph = NewObject<UAnimNextEdGraph>(CastChecked<UObject>(this), NAME_None, RF_Transactional);

			FunctionLibraryEdGraph->Schema = UAnimNextEdGraphSchema::StaticClass();
			FunctionLibraryEdGraph->bAllowRenaming = 0;
			FunctionLibraryEdGraph->bEditable = 0;
			FunctionLibraryEdGraph->bAllowDeletion = 0;
			FunctionLibraryEdGraph->bIsFunctionDefinition = false;
			FunctionLibraryEdGraph->ModelNodePath = RigVMClient.GetFunctionLibrary()->GetNodePath();
			FunctionLibraryEdGraph->Initialize(this);
		}

		// Init function library controllers
		for(URigVMLibraryNode* LibraryNode : RigVMClient.GetFunctionLibrary()->GetFunctions())
		{
			RigVMClient.GetOrCreateController(LibraryNode->GetContainedGraph());
		}
		
		if(bRecompileVM)
		{
			RecompileVM();
		}
	}

	for(UUAFRigVMAssetEntry* Entry : Entries)
	{
		Entry->Initialize(this);
	}

	InitializeAssetUserData();
}

void UUAFRigVMAssetEditorData::InitializeAssetUserData()
{
	if (IInterface_AssetUserData* OuterUserData = Cast<IInterface_AssetUserData>(GetOuter()))
	{
		if(!OuterUserData->HasAssetUserDataOfClass(GetAssetUserDataClass()))
		{
			OuterUserData->AddAssetUserDataOfClass(GetAssetUserDataClass());
		}
	}
}

void UUAFRigVMAssetEditorData::PostLoad()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::PostLoad);

	Super::PostLoad();

	GraphModels.Reset();

	// Postload our entries, as we need them for RefreshExternalModels
	for (UUAFRigVMAssetEntry* Entry : Entries)
	{
		Entry->ConditionalPostLoad();
	}

	RefreshExternalModels();

	Initialize(/*bRecompileVM*/false);

	// Mark this as being dirty so that we recompile when needed
	SetVMRecompilationRequired(true);

	// Queue compilation once the package has been fully loaded
	// This is necessary in case we have external packages that haven't post-loaded yet
	// However, if we are duplicating the asset OnEndLoadPackage won't be called
	FCoreUObjectDelegates::OnEndLoadPackage.AddUObject(this, &UUAFRigVMAssetEditorData::HandlePackageDone);
}

void UUAFRigVMAssetEditorData::RequestVMRecompilation()
{
	if (VMRecompilationBracket == 0)
	{
		RecompileVM();
	}
    else
    {
		SetVMRecompilationRequired(true);
		bVMRecompilationRequested = true;
	}
}

void UUAFRigVMAssetEditorData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	BroadcastModified(EAnimNextEditorDataNotifType::PropertyChanged, this);
}

void UUAFRigVMAssetEditorData::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	Super::PostTransacted(TransactionEvent);

	if (TransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo)
	{
		// An entry collected before its removal was undone cannot come back; drop the hole it leaves
		Entries.RemoveAll([](const TObjectPtr<UUAFRigVMAssetEntry>& Entry)
		{
			return Entry == nullptr;
		});

		RefreshExternalModels();
		BroadcastModified(EAnimNextEditorDataNotifType::UndoRedo, this);
	}
}

void UUAFRigVMAssetEditorData::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	{
		// We may not have compiled yet, so cache exports if we havent already
		if (!CachedExports.IsSet())
		{
			CachedExports = FAnimNextAssetRegistryExports();
			FAnimNextAssetRegistryExports& OutExports = CachedExports.GetValue();
			GetAnimNextAssetRegistryTags(Context, OutExports);
		}

		FString TagValue;
		FAnimNextAssetRegistryExports::StaticStruct()->ExportText(TagValue, &CachedExports.GetValue(), nullptr, nullptr, PPF_None, nullptr);
		Context.AddTag(FAssetRegistryTag(UE::UAF::ExportsAnimNextAssetRegistryTag, TagValue, FAssetRegistryTag::TT_Hidden));

		// Export an UAF AR data version tag, used together with GetAssetExportsAtVersion to force correct AR data for functionality that depends on a specific min-version
		Context.AddTag(FAssetRegistryTag(UE::UAF::AssetRegistryDataVersionTag, FString::FromInt(UE::UAF::UncookedOnly::FUAFAssetRegistryDataVersion::LatestVersion), FAssetRegistryTag::TT_Hidden));
	}

	const FArrayProperty* HeadersProperty = CastField<FArrayProperty>(FRigVMGraphFunctionHeaderArray::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigVMGraphFunctionHeaderArray, Headers)));
	if (HeadersProperty)
	{
		{
			FRigVMGraphFunctionHeaderArray FunctionExports;
			UE::UAF::UncookedOnly::FUtils::GetAssetFunctions(this, FunctionExports);

			if (FunctionExports.Headers.Num() > 0)
			{
				FString TagValue;
				HeadersProperty->ExportText_Direct(TagValue, &(FunctionExports.Headers), &(FunctionExports.Headers), nullptr, PPF_None, nullptr);
				Context.AddTag(FAssetRegistryTag(UE::UAF::AnimNextPublicGraphFunctionsExportsRegistryTag, TagValue, FAssetRegistryTag::TT_Hidden));
			}
		}

		{
			FRigVMGraphFunctionHeaderArray FunctionExports;
			UE::UAF::UncookedOnly::FUtils::GetAssetPrivateFunctions(this, FunctionExports);

			if (FunctionExports.Headers.Num() > 0)
			{
				FString TagValue;
				HeadersProperty->ExportText_Direct(TagValue, &(FunctionExports.Headers), &(FunctionExports.Headers), nullptr, PPF_None, nullptr);
				Context.AddTag(FAssetRegistryTag(UE::UAF::AnimNextPrivateGraphFunctionsExportsRegistryTag, TagValue, FAssetRegistryTag::TT_Hidden));
			}
		}
	}

	{
		// Export user defined events as notifies
		FString NotifyList = USkeleton::AnimNotifyTagDelimiter;
		for(FName EventName : RigVMClient.GetEntryNames(FRigVMFunction_UserDefinedEvent::StaticStruct()))
		{
			NotifyList += FString::Printf(TEXT("%s%s"), *EventName.ToString(), *USkeleton::AnimNotifyTagDelimiter);
		}
		Context.AddTag(FAssetRegistryTag(USkeleton::AnimNotifyTag, NotifyList, FAssetRegistryTag::TT_Hidden));
	}
}

bool UUAFRigVMAssetEditorData::Rename(const TCHAR* NewName, UObject* NewOuter, ERenameFlags Flags)
{
	FExternalPackageHelper::FRenameExternalObjectsHelperContext Context(this, Flags);
	return Super::Rename(NewName, NewOuter, Flags);
}

void UUAFRigVMAssetEditorData::PreDuplicate(FObjectDuplicationParameters& DupParams)
{
	UObject::PreDuplicate(DupParams);
	FExternalPackageHelper::DuplicateExternalPackages(this, DupParams);
}

void UUAFRigVMAssetEditorData::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);

	// Attach the external (entry) models first — GraphModels is not duplicated, and the remap below
	// must see ALL graphs or the entry graphs' references keep the source's identities.
	for (UUAFRigVMAssetEntry* Entry : Entries)
	{
		if (Entry)
		{
			Entry->ConditionalPostLoad();
		}
	}
	RefreshExternalModels();

	// Fresh function identities BEFORE HandlePackageDone patches and registers references.
	GetRigVMClient()->HandlePostDuplicate(bDuplicateForPIE);

	// A binding stores its target function's Guid outside the RigVM model; re-aim those onto this asset's new identities before the
	// recompile, with this asset's own function store as the header source. References into sibling assets of an Advanced Copy are
	// re-aimed in OnAdvancedCopyComplete, once every asset exists.
	RemapDuplicatedFunctionReferenceGuids(GetRigVMClient()->GetLastDuplicateFunctionGuidRemap(), UE::UAF::UncookedOnly::FUtils::GetFunctionHeadersByGuid(this));

	HandlePackageDone();
}

void UUAFRigVMAssetEditorData::HandlePackageDone(const FEndLoadPackageContext& Context)
{
	if (!Context.LoadedPackages.Contains(GetPackage()))
	{
		return;
	}
	// Deferred PostLoad tail: record on this package, not on the package whose end-load broadcast ran it.
	UE_TRACK_REFERENCING_PACKAGE_SCOPED(this, PackageAccessTrackingOps::NAME_PostLoad);
	HandlePackageDone();
}

void UUAFRigVMAssetEditorData::HandlePackageDone()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::HandlePackageDone);

	FCoreUObjectDelegates::OnEndLoadPackage.RemoveAll(this);

	{
		TGuardValue<bool> Guard(bScopedExternalVariableCachingEnabled, true);
		{
		    TGuardValue<bool> ReentrantGuardSelf(bSuspendModelNotificationsForSelf, true);
		    {
			    TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::PatchModelsOnLoad);
		    	GetRigVMClient()->PatchModelsOnLoad();
		    }
		    {
			    TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::RefreshAllModels);
		    	GetRigVMClient()->RefreshAllModels(ERigVMLoadType::PostLoad, false, bIsCompiling);
	    	}
		}

		ConditionalPatchFunctionsOnLoad();
		ScopeCachedExternalVariables.Reset();
	}

	// Register function references at RigVMBuildData
	if (URigVMBuildData* BuildData = URigVMBuildData::Get())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::RegisterFunctionReferences);

		TArray<FRigVMReferenceNodeData> ReferenceNodeDatas;
		const TArray<URigVMGraph*> AllModels = GetAllModels();
		for (URigVMGraph* ModelToVisit : AllModels)
		{
			for (URigVMNode* Node : ModelToVisit->GetNodes())
			{
				if (URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node))
				{
					ReferenceNodeDatas.Add(ReferenceNode->GetReferenceNodeData());
				}
			}
		}

		// update the build data from the current function references
		for (const FRigVMReferenceNodeData& ReferenceNodeData : ReferenceNodeDatas)
		{
			BuildData->RegisterFunctionReference(ReferenceNodeData);
		}

		BuildData->ClearInvalidReferences();
	}

	ReconstructAllNodes(); // If this is not executed on a node for whatever reason, it will appear transparent in the editor

	TGuardValue<bool> DisableCompilationNotifications(bSuspendCompilationNotifications, true);

	if (bUpgradeDataInterfacesOnLoad)
	{
		UpgradeDataInterfaces();
	}

	UpgradeLegacyBindableTextOnLoad();
	ReStampStaleFunctionReferencesOnLoad();

	RecompileVM();
}

namespace
{
// Rewrites pin defaults at the granularity of a whole bindable, because deeper sub-pins would split the value.
// A struct pin without sub-pins is rewritten whole, as its text can hold nested bindables.
void UpgradeLegacyBindableTextInPin(URigVMController* InController, URigVMPin* InPin)
{
	if (InPin->IsExecuteContext())
	{
		return;
	}

	const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(InPin->GetCPPTypeObject());
	const bool bAtomicValue = ScriptStruct != nullptr && !InPin->IsArray()
		&& (ScriptStruct->IsChildOf(FBindableValueBase::StaticStruct())
			|| InPin->GetSubPins().IsEmpty());
	if (!bAtomicValue)
	{
		for (URigVMPin* SubPin : InPin->GetSubPins())
		{
			UpgradeLegacyBindableTextInPin(InController, SubPin);
		}
		return;
	}

	const FString DefaultValue = InPin->GetDefaultValue();
	if (!DefaultValue.Contains(TEXT("__Binding")))
	{
		return;
	}

	// Importing reads the legacy field and exporting writes the current format, so the value needs no edit.
	// Values that point at invalid data can't be read, and they are reset by the rewrite.
	// PPF_CheckReferences makes the import warn about each object reference that can't be resolved.
	FInstancedStruct Value;
	Value.InitializeAs(ScriptStruct);
	{
		FRigVMPinDefaultValueImportErrorContext ErrorPipe(ELogVerbosity::Verbose);
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogExec, ErrorPipe.GetMaxVerbosity());
		if (ScriptStruct->ImportText(*DefaultValue, Value.GetMutableMemory(), nullptr, PPF_SerializedAsImportText | PPF_CheckReferences, &ErrorPipe, ScriptStruct->GetName()) == nullptr)
		{
			// Text that can't be parsed at all is kept as it is.
			return;
		}

		if (ErrorPipe.NumErrors > 0)
		{
			UE_LOGF(LogAnimation, Warning, "Upgrading the legacy bindable text in pin '%ls': the import reported %d errors, and the values it could not read were reset.",
				*InPin->GetPathName(), ErrorPipe.NumErrors);
		}
	}

	FString NewDefaultValue;
	// Passing the value as its own defaults forces a full export: pointer-equal defaults disable
	// per-property delta omission (see FProperty::ExportText_Direct).
	ScriptStruct->ExportText(NewDefaultValue, Value.GetMemory(), Value.GetMemory(), nullptr, PPF_SerializedAsImportText, nullptr);

	// A legacy __Binding field has no sub-pin, so it lives in the pin's own text.
	// RigVM only replaces that text when the new value has a member without a sub-pin, so clear it first.
	if (!InPin->GetSubPins().IsEmpty())
	{
		InController->SetPinDefaultValue(InPin, TEXT("()"), true, false, false, true);
	}

	InController->SetPinDefaultValue(InPin, NewDefaultValue, true, false, false, true);
}

// Imports an exported struct value, applies InFixer to it and exports it again; false when nothing changed.
bool FixUpExportedStructValue(const UScriptStruct* InScriptStruct, const FString& InValue, const TCHAR* InExportedTextMarker,
	TFunctionRef<int32(const UStruct*, void*)> InFixer, FString& OutValue)
{
	// Any value that could need fixing carries the marker in its exported text
	if (!InValue.Contains(InExportedTextMarker))
	{
		return false;
	}

	FInstancedStruct Value;
	Value.InitializeAs(InScriptStruct);
	{
		FRigVMPinDefaultValueImportErrorContext ErrorPipe(ELogVerbosity::Verbose);
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogExec, ErrorPipe.GetMaxVerbosity());
		InScriptStruct->ImportText(*InValue, Value.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, &ErrorPipe, InScriptStruct->GetName());
	}

	if (InFixer(InScriptStruct, Value.GetMutableMemory()) <= 0)
	{
		return false;
	}

	// Passing the value as its own defaults forces a full export: pointer-equal defaults disable
	// per-property delta omission (see FProperty::ExportText_Direct).
	OutValue.Reset();
	InScriptStruct->ExportText(OutValue, Value.GetMemory(), Value.GetMemory(), nullptr, PPF_SerializedAsImportText, nullptr);
	return true;
}

// Rewrites at the granularity of a whole value of the matched struct or of a bindable; deeper sub-pins would split the value.
void FixUpStructValuesInPin(URigVMController* InController, URigVMPin* InPin, const UScriptStruct* InMatchType, const TCHAR* InExportedTextMarker,
	TFunctionRef<int32(const UStruct*, void*)> InFixer)
{
	using namespace UE::UAF::UncookedOnly;

	if (InPin->IsExecuteContext())
	{
		return;
	}

	const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(InPin->GetCPPTypeObject());
	const bool bAtomicValue = ScriptStruct != nullptr && !InPin->IsArray()
		&& (ScriptStruct == InMatchType
			|| ScriptStruct->IsChildOf(FBindableValueBase::StaticStruct())
			|| ScriptStruct->IsChildOf(FBindableOutputBase::StaticStruct())
			|| InPin->GetSubPins().IsEmpty());
	if (!bAtomicValue)
	{
		for (URigVMPin* SubPin : InPin->GetSubPins())
		{
			FixUpStructValuesInPin(InController, SubPin, InMatchType, InExportedTextMarker, InFixer);
		}
		return;
	}

	FString NewDefaultValue;
	if (FixUpExportedStructValue(ScriptStruct, InPin->GetDefaultValue(), InExportedTextMarker, InFixer, NewDefaultValue))
	{
		InController->SetPinDefaultValue(InPin, NewDefaultValue, true, false, false, true);
	}
}
}

void UUAFRigVMAssetEditorData::UpgradeLegacyBindableTextOnLoad()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::UpgradeLegacyBindableTextOnLoad);

	// Bindables saved before their binding became a reflected property hold it in a legacy __Binding text field.
	// This runs during load, which cannot dirty the package, so the asset heals on disk at its next save.
	for (URigVMGraph* Graph : GetAllModels())
	{
		if (URigVMController* Controller = GetRigVMClient()->GetOrCreateController(Graph))
		{
			FRigVMControllerNotifGuard NotifGuard(Controller);

			for (URigVMNode* Node : Graph->GetNodes())
			{
				for (URigVMPin* Pin : Node->GetPins())
				{
					UpgradeLegacyBindableTextInPin(Controller, Pin);
				}
			}
		}
	}
}

void UUAFRigVMAssetEditorData::ReStampStaleFunctionReferencesOnLoad()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::ReStampStaleFunctionReferencesOnLoad);

	using namespace UE::UAF::UncookedOnly;

	// References saved while FromHeader stamped the variant Guid fail runtime dispatch, which matches the
	// compiled identity Guid only. Fix them in memory wherever they are stored; the recompile that follows
	// on load bakes the corrected Guids, and the asset heals on disk at its next save.
	FixUpFunctionReferences([](const UStruct* InStructType, void* InStructMemory)
	{
		return BindingPropertyUtils::ReStampStaleFunctionReferences(InStructType, InStructMemory);
	});
}

bool UUAFRigVMAssetEditorData::OnAdvancedCopyComplete(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	// The base host relocates identifiers, type maps and exported-text paths; UAF adds only the binding fixup.
	const bool bBaseChanged = IRigVMClientHost::OnAdvancedCopyComplete(Redirects);

	// The base remap re-pointed label references to the copied collections; their label Guids are still the source's.
	const int32 NumLabelReferencesRemapped = RemapLabelReferencesToDuplicatedCollections(Redirects);

	// Final pass once every asset in the copy is duplicated: references to siblings copied later were unresolvable in PostDuplicate.
	// The accumulated maps are reset when the copy starts and when it ends, which scopes them to this copy; this is their only reader.
	const int32 NumRemapped = RemapDuplicatedFunctionReferenceGuids(FRigVMClient::GetAccumulatedDuplicateFunctionGuidRemap(), FRigVMClient::GetAccumulatedDuplicateFunctionHeaders());

	// This asset's compiled binding data has to be regenerated: StateTree and UAF binding blobs store function references as full
	// object paths that no remap sees, and only a recompile rewrites them (it took the dual-mount PIE of a copied level from
	// hundreds of missing-function errors to none). It is a request, not a compile: the RigVM customization calls this per asset
	// while the batch is still half-remapped and holds every host's auto recompile, then compiles every host once, callees before
	// callers, with consistent types. A compile here ran against the mixed types and the VM refuses that bytecode. Without such a
	// bracket (no customization in the copy) the request compiles immediately, as before.
	RequestAutoVMRecompilation();

	// The recompile changed derived data, so the asset is saved whatever the remaps did.
	return bBaseChanged || NumRemapped > 0 || NumLabelReferencesRemapped > 0 || true;
}

int32 UUAFRigVMAssetEditorData::RemapDuplicatedFunctionReferenceGuids(const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders)
{
	using namespace UE::UAF::UncookedOnly;

	if (InFunctionGuidOldToNew.IsEmpty())
	{
		return 0;
	}

	int32 NumRemapped = 0;
	const UUAFRigVMAsset* OwningAsset = FUtils::GetAsset<UUAFRigVMAsset>(this);

	FixUpFunctionReferences([&InFunctionGuidOldToNew, &InPublishedHeaders, &NumRemapped, OwningAsset](const UStruct* InStructType, void* InStructMemory)
	{
		const int32 NumHere = BindingPropertyUtils::RemapDuplicatedFunctionReferenceGuids(InStructType, InStructMemory, InFunctionGuidOldToNew, InPublishedHeaders, OwningAsset);
		NumRemapped += NumHere;
		return NumHere;
	});

	return NumRemapped;
}

void UUAFRigVMAssetEditorData::FixUpFunctionReferences(TFunctionRef<int32(const UStruct*, void*)> InFixer)
{
	// Any value that could need re-stamping carries a serialized Guid in its exported text
	FixUpStructValues(FAnimNextFunctionReference::StaticStruct(), TEXT("FunctionGuid="), InFixer);
}

int32 UUAFRigVMAssetEditorData::RemapLabelReferencesToDuplicatedCollections(const TMap<FSoftObjectPath, FSoftObjectPath>& InRedirects)
{
	using namespace UE::UAF::UncookedOnly;

	// Both ends are loaded: the copy was duplicated from the source during this copy
	BindingPropertyUtils::FLabelCollectionSources Sources;
	for (const TPair<FSoftObjectPath, FSoftObjectPath>& Redirect : InRedirects)
	{
		if (const UAbstractSkeletonLabelCollection* Copy = Cast<UAbstractSkeletonLabelCollection>(Redirect.Value.ResolveObject()))
		{
			if (const UAbstractSkeletonLabelCollection* Source = Cast<UAbstractSkeletonLabelCollection>(Redirect.Key.ResolveObject()))
			{
				Sources.Add(Copy, Source);
			}
		}
	}
	if (Sources.IsEmpty())
	{
		return 0;
	}

	int32 NumRemapped = 0;
	FixUpStructValues(FUAFLabelReference::StaticStruct(), TEXT("LabelGuid="), [&NumRemapped, &Sources](const UStruct* InStructType, void* InStructMemory)
	{
		const int32 NumHere = BindingPropertyUtils::RemapLabelReferencesToDuplicatedCollections(InStructType, InStructMemory, Sources);
		NumRemapped += NumHere;
		return NumHere;
	});
	return NumRemapped;
}

// Shared traversal for the function-reference and label-reference fixups; they differ only in what they do to a value.
void UUAFRigVMAssetEditorData::FixUpStructValues(const UScriptStruct* InMatchType, const TCHAR* InExportedTextMarker, TFunctionRef<int32(const UStruct*, void*)> InFixer)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	if (Asset == nullptr)
	{
		return;
	}

	// Instanced data anywhere under the asset (state tree nodes, layer providers, anim node descs, ...).
	// Graph models keep their values as pin default text instead and are handled below.
	InFixer(Asset->GetClass(), Asset);

	// Gather first: resolving a reference can create UObjects via the asset registry, which ForEachObjectWithOuter forbids.
	TArray<UObject*> SubObjects;
	GetObjectsWithOuter(Asset, SubObjects, EGetObjectsFlags::IncludeNestedObjects);
	for (UObject* SubObject : SubObjects)
	{
		if (!SubObject->IsA<URigVMGraph>() && !SubObject->IsInA(URigVMGraph::StaticClass())
			&& !SubObject->IsA<UEdGraph>() && !SubObject->IsInA(UEdGraph::StaticClass()))
		{
			InFixer(SubObject->GetClass(), SubObject);
		}
	}

	for (URigVMGraph* Graph : GetAllModels())
	{
		URigVMController* Controller = GetRigVMClient()->GetOrCreateController(Graph);
		if (Controller == nullptr)
		{
			continue;
		}

		FRigVMControllerNotifGuard NotifGuard(Controller);
		for (URigVMNode* Node : Graph->GetNodes())
		{
			for (URigVMPin* Pin : Node->GetPins())
			{
				FixUpStructValuesInPin(Controller, Pin, InMatchType, InExportedTextMarker, InFixer);
			}
		}
	}

	// A trait root pin also keeps its default as text in a property bag, which the pin walk above does not reach
	GetRigVMClient()->RemapTraitDefaultValues([InExportedTextMarker, &InFixer](const UScriptStruct* InTraitStruct, const FString& InValue, FString& OutValue)
	{
		return InTraitStruct != nullptr && FixUpExportedStructValue(InTraitStruct, InValue, InExportedTextMarker, InFixer, OutValue);
	});
}

void UUAFRigVMAssetEditorData::GetAnimNextAssetRegistryTags(FAssetRegistryTagsContext& Context, FAnimNextAssetRegistryExports& OutExports) const
{	
	UE::UAF::UncookedOnly::FUtils::GetAssetVariableExports(this, OutExports, Context);
}

void UUAFRigVMAssetEditorData::RefreshAllModels(ERigVMLoadType InLoadType)
{
}

void UUAFRigVMAssetEditorData::OnRigVMRegistryChanged()
{
	GetRigVMClient()->RefreshAllModels(ERigVMLoadType::PostLoad, false, bIsCompiling);
	//RebuildGraphFromModel(); // TODO zzz : Move from blueprint to client
}

void UUAFRigVMAssetEditorData::RequestRigVMInit()
{
	// TODO zzz : How we do this on AnimNext ?
}

URigVMGraph* UUAFRigVMAssetEditorData::GetModel(const UEdGraph* InEdGraph) const
{
	return RigVMClient.GetModel(InEdGraph);
}

URigVMGraph* UUAFRigVMAssetEditorData::GetModel(const FString& InNodePath) const
{
	return RigVMClient.GetModel(InNodePath);
}

URigVMGraph* UUAFRigVMAssetEditorData::GetDefaultModel() const 
{
	return RigVMClient.GetDefaultModel();
}

TArray<URigVMGraph*> UUAFRigVMAssetEditorData::GetAllModels() const
{
	return RigVMClient.GetAllModels(true, true);
}

URigVMFunctionLibrary* UUAFRigVMAssetEditorData::GetLocalFunctionLibrary() const
{
	return RigVMClient.GetFunctionLibrary();
}

URigVMFunctionLibrary* UUAFRigVMAssetEditorData::GetOrCreateLocalFunctionLibrary(bool bSetupUndoRedo)
{
	return RigVMClient.GetOrCreateFunctionLibrary(bSetupUndoRedo);
}

URigVMGraph* UUAFRigVMAssetEditorData::AddModel(FString InName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	TGuardValue<bool> EnablePythonPrint(bSuspendPythonMessagesForRigVMClient, !bPrintPythonCommand);
	return RigVMClient.AddModel(InName, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetEditorData::RemoveModel(FString InName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	TGuardValue<bool> EnablePythonPrint(bSuspendPythonMessagesForRigVMClient, !bPrintPythonCommand);
	return RigVMClient.RemoveModel(InName, bSetupUndoRedo, bPrintPythonCommand);
}

FRigVMGetFocusedGraph& UUAFRigVMAssetEditorData::OnGetFocusedGraph()
{
	return RigVMClient.OnGetFocusedGraph();
}

const FRigVMGetFocusedGraph& UUAFRigVMAssetEditorData::OnGetFocusedGraph() const
{
	return RigVMClient.OnGetFocusedGraph();
}

URigVMGraph* UUAFRigVMAssetEditorData::GetFocusedModel() const
{
	return RigVMClient.GetFocusedModel();
}

URigVMController* UUAFRigVMAssetEditorData::GetController(const URigVMGraph* InGraph) const
{
	return RigVMClient.GetController(InGraph);
};

URigVMController* UUAFRigVMAssetEditorData::GetControllerByName(const FString InGraphName) const
{
	return RigVMClient.GetControllerByName(InGraphName);
};

URigVMController* UUAFRigVMAssetEditorData::GetOrCreateController(URigVMGraph* InGraph)
{
	return RigVMClient.GetOrCreateController(InGraph);
};

URigVMController* UUAFRigVMAssetEditorData::GetController(const UEdGraph* InEdGraph) const
{
	return RigVMClient.GetController(InEdGraph);
};

URigVMController* UUAFRigVMAssetEditorData::GetOrCreateController(const UEdGraph* InEdGraph)
{
	return RigVMClient.GetOrCreateController(InEdGraph);
};

TArray<FString> UUAFRigVMAssetEditorData::GeneratePythonCommands()
{
	return TArray<FString>();
}

void UUAFRigVMAssetEditorData::SetupPinRedirectorsForBackwardsCompatibility()
{
}

FRigVMGraphModifiedEvent& UUAFRigVMAssetEditorData::OnModified()
{
	return RigVMGraphModifiedEvent;
}

bool UUAFRigVMAssetEditorData::IsFunctionPublic(const FName& InFunctionName) const
{
	return GetLocalFunctionLibrary()->IsFunctionPublic(InFunctionName);
}

void UUAFRigVMAssetEditorData::MarkFunctionPublic(const FName& InFunctionName, bool bIsPublic)
{
	if (IsFunctionPublic(InFunctionName) == bIsPublic)
	{
		return;
	}

	URigVMController* Controller = RigVMClient.GetOrCreateController(GetLocalFunctionLibrary());
	Controller->MarkFunctionAsPublic(InFunctionName, bIsPublic);
}

void UUAFRigVMAssetEditorData::RenameGraph(const FString& InNodePath, const FName& InNewName)
{
	if (URigVMGraph* ModelForNodePath = GetModel(InNodePath))
	{
		if (UEdGraph* EdGraph = Cast<UEdGraph>(GetEditorObjectForRigVMGraph(ModelForNodePath)))
		{
			RigVMClient.RenameModel(InNodePath, InNewName, true);
		}
	}
}

UClass* UUAFRigVMAssetEditorData::GetRigVMSchemaClass() const
{
	return UUAFRigVMAssetSchema::StaticClass();
}

UScriptStruct* UUAFRigVMAssetEditorData::GetRigVMExecuteContextStruct() const 
{
	return FAnimNextExecuteContext::StaticStruct();
}

UClass* UUAFRigVMAssetEditorData::GetRigVMEdGraphClass() const 
{
	return UAnimNextEdGraph::StaticClass();
}

UClass* UUAFRigVMAssetEditorData::GetRigVMEdGraphNodeClass() const
{
	return UAnimNextEdGraphNode::StaticClass();
}

UClass* UUAFRigVMAssetEditorData::GetRigVMEdGraphSchemaClass() const
{
	return UAnimNextEdGraphSchema::StaticClass();
}

UClass* UUAFRigVMAssetEditorData::GetRigVMEditorSettingsClass() const
{
	return URigVMEditorSettings::StaticClass();
}

FRigVMClient* UUAFRigVMAssetEditorData::GetRigVMClient()
{
	return &RigVMClient;
}

const FRigVMClient* UUAFRigVMAssetEditorData::GetRigVMClient() const
{
	return &RigVMClient;
}

TScriptInterface<IRigVMGraphFunctionHost> UUAFRigVMAssetEditorData::GetRigVMGraphFunctionHost()
{
	return this;
}

TScriptInterface<const IRigVMGraphFunctionHost> UUAFRigVMAssetEditorData::GetRigVMGraphFunctionHost() const
{
	return this;
}

void UUAFRigVMAssetEditorData::HandleRigVMGraphAdded(const FRigVMClient* InClient, const FString& InNodePath)
{
	if(URigVMGraph* RigVMGraph = InClient->GetModel(InNodePath))
	{
		RigVMGraph->SetExecuteContextStruct(GetExecuteContextStruct());

		if(!HasAnyFlags(RF_ClassDefaultObject | RF_NeedInitialization | RF_NeedLoad | RF_NeedPostLoad) &&
			GetOuter() != GetTransientPackage())
		{
			CreateEdGraph(RigVMGraph, true);
			RequestAutoVMRecompilation();
		}
		
#if WITH_EDITOR
		if(!bSuspendPythonMessagesForRigVMClient)
		{
			const FString AssetName = RigVMGraph->GetSchema()->GetSanitizedName(GetName(), true, false);
			RigVMPythonUtils::Print(AssetName, FString::Printf(TEXT("asset.add_graph('%s')"), *RigVMGraph->GetName()));
		}
#endif
	}
}

void UUAFRigVMAssetEditorData::HandleRigVMGraphRemoved(const FRigVMClient* InClient, const FString& InNodePath)
{
	if(URigVMGraph* RigVMGraph = InClient->GetModel(InNodePath))
	{
		if (UUAFRigVMAssetEntry* Entry = FindEntryForRigVMGraph(RigVMGraph))
		{
			if (IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
			{
				GraphInterface->SetRigVMGraph(nullptr);
			}
		}
		GraphModels.Remove(RigVMGraph);

		RemoveEdGraph(RigVMGraph);
		RequestAutoVMRecompilation();

#if WITH_EDITOR
		if(!bSuspendPythonMessagesForRigVMClient)
		{
			const FString AssetName = RigVMGraph->GetSchema()->GetSanitizedName(GetName(), true, false);
			RigVMPythonUtils::Print(AssetName, FString::Printf(TEXT("asset.remove_graph('%s')"), *RigVMGraph->GetName()));
		}
#endif
	}
}

void UUAFRigVMAssetEditorData::HandleRigVMGraphRenamed(const FRigVMClient* InClient, const FString& InOldNodePath, const FString& InNewNodePath)
{
	if (InClient->GetModel(InNewNodePath))
	{
		TArray<UEdGraph*> EdGraphs = GetAllEdGraphs();
		for (UEdGraph* EdGraph : EdGraphs)
		{
			if (URigVMEdGraph* RigGraph = Cast<URigVMEdGraph>(EdGraph))
			{
				RigGraph->HandleRigVMGraphRenamed(InOldNodePath, InNewNodePath);
			}
		}
	}
}


void UUAFRigVMAssetEditorData::HandleConfigureRigVMController(const FRigVMClient* InClient, URigVMController* InControllerToConfigure)
{
	InControllerToConfigure->OnModified().AddUObject(this, &UUAFRigVMAssetEditorData::HandleModifiedEvent);

	TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakThis(this);

	InControllerToConfigure->GetExternalVariablesDelegate.BindLambda([](URigVMGraph* InGraph) -> TArray<FRigVMExternalVariable> {
		if (InGraph)
		{
			if(URigVMHost* RigVMHost = InGraph->GetTypedOuter<URigVMHost>())
			{
				return RigVMHost->GetExternalVariables();
			}
		}
		return TArray<FRigVMExternalVariable>();
	});
	
	// this delegate is used by the controller
	// to retrieve the current bytecode of the VM
	InControllerToConfigure->GetCurrentByteCodeDelegate.BindLambda([WeakThis]() -> const FRigVMByteCode*
	{
		if (WeakThis.IsValid())
		{
			if(UUAFRigVMAsset* Asset = WeakThis->GetTypedOuter<UUAFRigVMAsset>())
			{
				if (Asset->VM)
				{
					return &Asset->VM->GetByteCode();
				}
			}
		}
		return nullptr;

	});

#if WITH_EDITOR
	InControllerToConfigure->SetupDefaultUnitNodeDelegates(TDelegate<FName(FRigVMExternalVariable, FString)>::CreateLambda(
		[](FRigVMExternalVariable InVariableToCreate, FString InDefaultValue) -> FName
		{
			return NAME_None;
		}
	));
#endif
}

UObject* UUAFRigVMAssetEditorData::GetEditorObjectForRigVMGraph(const URigVMGraph* InVMGraph) const
{
	if(InVMGraph)
	{
		if (InVMGraph->IsA<URigVMFunctionLibrary>())
		{
			return Cast<UObject>(FunctionLibraryEdGraph.Get());
		}

		const auto FindSubgraph = ([](const FString SearchGraphNodePath, URigVMEdGraph* EdGraph) -> URigVMEdGraph*
		{
			TArray<UEdGraph*> SubGraphs;
			EdGraph->GetAllChildrenGraphs(SubGraphs);
			for (UEdGraph* SubGraph : SubGraphs)
			{
				if (URigVMEdGraph* RigVMEdGraph = Cast<URigVMEdGraph>(SubGraph))
				{
					if (RigVMEdGraph->GetRigVMNodePath() == SearchGraphNodePath)
					{
						return RigVMEdGraph;
					}
				}
			}
			return nullptr;
		});

		const FString GraphNodePath = InVMGraph->GetNodePath();
		for(UUAFRigVMAssetEntry* Entry : Entries)
		{
			if(IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
			{
				URigVMEdGraph* EdGraph = GraphInterface->GetEdGraph();

				if (const URigVMGraph* RigVMGraph = GraphInterface->GetRigVMGraph())
				{
					if (RigVMGraph == InVMGraph)
					{
						return EdGraph;
					}
				}

				if (EdGraph == nullptr)
				{
					continue;
				}

				if (URigVMEdGraph* RigVMEdGraph = FindSubgraph(GraphNodePath, EdGraph))
				{
					return RigVMEdGraph;
				}
			}
		}

		for (const TObjectPtr<URigVMEdGraph>& FunctionEdGraph : FunctionEdGraphs)
		{
			if (FunctionEdGraph->ModelNodePath == GraphNodePath)
			{
				return FunctionEdGraph;
			}

			if (URigVMEdGraph* RigVMEdGraph = FindSubgraph(GraphNodePath, FunctionEdGraph))
			{
				return RigVMEdGraph;
			}
		}
	}
	return nullptr;
}

URigVMGraph* UUAFRigVMAssetEditorData::GetRigVMGraphForEditorObject(UObject* InObject) const
{
	if(const URigVMEdGraph* Graph = Cast<URigVMEdGraph>(InObject))
	{
		if (Graph->bIsFunctionDefinition)
		{
			if (URigVMLibraryNode* LibraryNode = RigVMClient.GetFunctionLibrary()->FindFunction(*Graph->ModelNodePath))
			{
				return LibraryNode->GetContainedGraph();
			}
		}
		else
		{
			return RigVMClient.GetModel(Graph->ModelNodePath);
		}
	}

	return nullptr;
}

FRigVMGraphFunctionStore* UUAFRigVMAssetEditorData::GetRigVMGraphFunctionStore()
{
	ConditionalPatchFunctionsOnLoad();
	return &GraphFunctionStore;
}

const FRigVMGraphFunctionStore* UUAFRigVMAssetEditorData::GetRigVMGraphFunctionStore() const
{
	return &GraphFunctionStore;
}

TObjectPtr<URigVMGraph> UUAFRigVMAssetEditorData::CreateContainedGraphModel(URigVMCollapseNode* CollapseNode, const FName& Name)
{
	check(CollapseNode);

	TObjectPtr<URigVMGraph> Model = NewObject<URigVMGraph>(CollapseNode, Name);

	check(CollapseNode->GetGraph());
	if (CollapseNode->GetGraph()->GetSchema() != nullptr)
	{
		Model->SetSchemaClass(CollapseNode->GetGraph()->GetSchema()->GetClass());
	}
	else
	{
		Model->SetSchemaClass(RigVMClient.GetDefaultSchemaClass());
	}

	URigVMGraph* CollapseNodeModelRootGraph = CollapseNode->GetRootGraph();
	check(CollapseNodeModelRootGraph);

	return Model;
}

void UUAFRigVMAssetEditorData::BuildFunctionHeadersContext(const FRigVMCompileSettings& InSettings, FAnimNextGetFunctionHeaderCompileContext& OutCompileContext) const
{
	// Accumulate all bound function references for this asset
	ForEachBindingProperty<FAnimNextFunctionReference>([&OutCompileContext](const FAnimNextFunctionReference& InReference, const UE::UAF::UncookedOnly::FUAFBindingSite&)
	{
		OutCompileContext.AddBoundFunction(InReference);
	});

	for (const FRigVMGraphFunctionData& FunctionData : GraphFunctionStore.PublicFunctions)
	{
		if (FunctionData.Header.IsValid())
		{
			FAnimNextProgrammaticFunctionHeader AnimNextFunctionHeader = {};
			AnimNextFunctionHeader.FunctionHeader = FunctionData.Header;
			AnimNextFunctionHeader.bIsPublic = true;
			OutCompileContext.AddUniqueFunctionHeader(AnimNextFunctionHeader);
		}
	}

	// Private functions get a wrapper ONLY when bound inside of the owning asset
	const TArray<FAnimNextFunctionReference>& BoundReferences = OutCompileContext.GetBoundFunctions();
	const UObject* OwningAsset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);

	auto IsPrivateFunctionBound = [OwningAsset, &BoundReferences](const FRigVMGraphFunctionHeader& InHeader)
	{
		const FGuid HeaderGuid = InHeader.LibraryPointer.GetGuid();
		// Legacy match: references saved before FromHeader switched to the identity Guid hold the variant Guid.
		const FGuid& LegacyVariantGuid = InHeader.Variant.Guid;
		const FName ExpectedEventName(*UE::UAF::MakeInternalCallEventName(InHeader.Name.ToString()));
		return BoundReferences.ContainsByPredicate([OwningAsset, &HeaderGuid, &LegacyVariantGuid, &ExpectedEventName](const FAnimNextFunctionReference& InReference)
		{
			if (InReference.GetObject() != OwningAsset)
			{
				return false;
			}
			if (HeaderGuid.IsValid() && InReference.GetFunctionGuid() == HeaderGuid)
			{
				return true;
			}
			if (LegacyVariantGuid.IsValid() && InReference.GetFunctionGuid() == LegacyVariantGuid)
			{
				return true;
			}
			if (!ExpectedEventName.IsNone() && InReference.GetEventName() == ExpectedEventName)
			{
				return true;
			}
			return false;
		});
	};

	for (const FRigVMGraphFunctionData& FunctionData : GraphFunctionStore.PrivateFunctions)
	{
		if (!FunctionData.Header.IsValid())
		{
			continue;
		}
		if (!IsPrivateFunctionBound(FunctionData.Header))
		{
			continue;
		}
		FAnimNextProgrammaticFunctionHeader AnimNextFunctionHeader = {};
		AnimNextFunctionHeader.FunctionHeader = FunctionData.Header;
		AnimNextFunctionHeader.bIsPublic = false;
		OutCompileContext.AddUniqueFunctionHeader(AnimNextFunctionHeader);
	}
}

void UUAFRigVMAssetEditorData::ForEachBindingProperty(const UStruct* InMatchType, UE::UAF::UncookedOnly::FBindableVisitor InVisitor) const
{
	const FRigVMClient* VMClient = GetRigVMClient();
	if (VMClient == nullptr)
	{
		return;
	}

	// Walk pin defaults across all graphs (recursive, including collapse + function graphs) for InMatchType struct properties
	for (const URigVMGraph* Graph : VMClient->GetAllModels(true, true))
	{
		if (Graph == nullptr)
		{
			continue;
		}

		TOptional<URigVMEdGraph*> EdGraph;
		for (const URigVMNode* Node : Graph->GetNodes())
		{
			if (Node == nullptr)
			{
				continue;
			}

			auto GetEdGraph = [&EdGraph, this, Graph]() -> URigVMEdGraph*
			{
				if (!EdGraph.IsSet())
				{
					EdGraph = Cast<URigVMEdGraph>(GetEditorObjectForRigVMGraph(Graph));
				}

				return EdGraph.GetValue();
			};

			URigVMEdGraphNode* const EdNode = GetEdGraph() ? Cast<URigVMEdGraphNode>(GetEdGraph()->FindNodeForModelNodeName (Node->GetFName())) : nullptr;

			for (const URigVMPin* Pin : Node->GetPins())
			{
				if (const UScriptStruct* PinStruct = Cast<UScriptStruct>(Pin->GetCPPTypeObject()))
				{
					if (!UE::UAF::UncookedOnly::BindingPropertyUtils::CanContainMatchType(PinStruct, InMatchType))
					{
						continue;
					}

					// Traits are deprecated; their bindables aren't supported by variable rename/replace.
					if (Pin->IsTraitPin())
					{
						continue;
					}

					// Import the pin default value onto a struct instance and walk its properties
					const FStringView DefaultValue = Pin->GetDefaultValueView();
					FInstancedStruct PinStructValue;
					PinStructValue.InitializeAs(PinStruct);
					PinStruct->ImportText(DefaultValue.GetData(), PinStructValue.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, nullptr, PinStruct->GetName());

					const FString PinSegmentPath = Pin->GetSegmentPath(true);
					UE::UAF::UncookedOnly::BindingPropertyUtils::Visit(PinStructValue, InMatchType,
						[&InVisitor, EdNode, &PinSegmentPath](const void* NodeMemory, const UE::UAF::UncookedOnly::FUAFBindingSite& Site)
						{
							// Wrap the visitor to allow for attaching and populating correct navigation request
							UE::UAF::UncookedOnly::FUAFBindingSite NavigableSite = Site;

							if (EdNode != nullptr)
							{
								NavigableSite.BuildNavigationRequest = [EdNode, PinSegmentPath, PropertyPath = Site.PropertyPath]()
								{
									FString FullPath = PinSegmentPath;
									if (!PropertyPath.IsEmpty())
									{
										FullPath += TEXT(".") + PropertyPath;
									}
									return FWorkspaceNavigationRequest::MakeForDetails(EdNode, FullPath);
								};
							}
							else
							{
								// Nothing focusable here, so opt out of the default and let the warning stay anchored to the node.
								NavigableSite.BuildNavigationRequest = []()
								{
									return TInstancedStruct<FWorkspaceNavigationRequest>();
								};
							}

							InVisitor(NodeMemory, NavigableSite);
						}, Pin);
				}
			}
		}
	}
}

void UUAFRigVMAssetEditorData::ForEachVariableReference(UE::UAF::UncookedOnly::FVariableReferenceVisitor InVisitor) const
{
	using namespace UE::UAF::UncookedOnly;

	const UUAFRigVMAsset* ThisAsset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	const FRigVMClient* VMClient = GetRigVMClient();
	if (VMClient == nullptr)
	{
		return;
	}

	// Variable / shared-variable nodes hold the reference at the model level.
	// Recursive: covers collapse subgraphs + function graphs, same traversal as the binding half below.
	for (const URigVMGraph* Graph : VMClient->GetAllModels(true, true))
	{
		if (Graph == nullptr)
		{
			continue;
		}

		// Resolve the editor graph once per model graph - an expensive lookup shared by all its variable nodes.
		URigVMEdGraph* const EdGraph = [this, Graph]() -> URigVMEdGraph*
		{
			return Cast<URigVMEdGraph>(GetEditorObjectForRigVMGraph(Graph));
		}();

		for (const URigVMNode* Node : Graph->GetNodes())
		{
			const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node);
			if (VariableNode == nullptr)
			{
				continue;
			}
			
			// Variable might not resolve after load (will be caught as compilation error, but should not impact variable reference walking)

			const FName VariableName = VariableNode->GetVariableName();
			if (VariableName.IsNone())
			{
				continue;
			}

			// Skip any Model nodes which do not have an equivalent EditorNode (e.g. Injected VariableNodes)
			const URigVMEdGraphNode* EdGraphNode = EdGraph ? Cast<URigVMEdGraphNode>(EdGraph->FindNodeForModelNodeName(VariableNode->GetFName())) : nullptr;
			if (EdGraphNode == nullptr)
			{
				continue;
			}

			const UUAFSharedVariableNode* SharedVarNode = Cast<UUAFSharedVariableNode>(VariableNode);
			const UObject* SourceObject = SharedVarNode
				? (SharedVarNode->Asset ? static_cast<const UObject*>(SharedVarNode->Asset) : static_cast<const UObject*>(SharedVarNode->Struct))
				: static_cast<const UObject*>(ThisAsset);
			if (SourceObject == nullptr)
			{
				continue;
			}

			const URigVMPin* ValuePin = VariableNode->GetValuePin();

			FUAFVariableReferenceSite Site;
			Site.Reference = FAnimNextVariableReference::FromName(VariableName, SourceObject);
			Site.OwningObject = VariableNode;
			Site.ReferencePath = ValuePin ? ValuePin->GetPinPath() : FString();
			Site.Flags = VariableNode->IsGetter() ? EAnimNextExportedVariableFlags::Read : EAnimNextExportedVariableFlags::Write;
			InVisitor(Site);
		}
	}

	ForEachBindingProperty<FUAFOutputPropertyBinding>([&InVisitor](const FUAFOutputPropertyBinding& Binding, const FUAFBindingSite& BindingSite)
	{
		if (Binding.TargetVariable.IsNone() || !BindingSite.GetOwningObject())
		{
			return;
		}
		FUAFVariableReferenceSite Site;
		Site.Reference = Binding.TargetVariable;
		Site.OwningObject = BindingSite.GetOwningObject();
		Site.ReferencePath = BindingSite.PropertyPath;
		Site.OwningOutput = BindingSite.OwningOutput;
		Site.Flags = EAnimNextExportedVariableFlags::Write;
		InVisitor(Site);
	});

	// Bindable-value bindings (pin-default structs, UPROPERTYs, etc.) hold the reference inside FUAFPropertyBinding.
	ForEachBindingProperty<FBindableValueBase>([&InVisitor](const FBindableValueBase& InBindable, const FUAFBindingSite& InBindingSite)
	{
		const FUAFPropertyBinding* Binding = InBindable.GetBinding();
		if (Binding == nullptr || Binding->SourceType == EUAFBindingSourceType::Function || Binding->SourceVariable.IsNone() || InBindingSite.GetOwningObject() == nullptr)
		{
			return;
		}

		FUAFVariableReferenceSite Site;
		Site.Reference = Binding->SourceVariable;
		Site.OwningObject = InBindingSite.GetOwningObject();
		Site.ReferencePath = InBindingSite.PropertyPath;
		Site.OwningBindable = InBindingSite.GetOwningBindable();
		Site.Flags = EAnimNextExportedVariableFlags::Read;
		InVisitor(Site);
	});
}

template<typename TBindable>
bool UUAFRigVMAssetEditorData::MutatePinBindableAtSite(
	const UE::UAF::UncookedOnly::FUAFBindingSite& InSite,
	TBindable* (*InResolve)(void*, const UStruct*, const FString&),
	TFunctionRef<void(TBindable*)> InMutate,
	bool bSetupUndoRedo)
{
	// A RigVM binding site is owned by the specific pin that hosts it
	URigVMPin* Pin = Cast<URigVMPin>(const_cast<UObject*>(InSite.GetOwningObject()));
	const UScriptStruct* PinStruct = Pin ? Cast<UScriptStruct>(Pin->GetCPPTypeObject()) : nullptr;
	// Traits are deprecated; bindable write-back is supported only on regular struct pins.
	if (PinStruct == nullptr || Pin->IsTraitPin())
	{
		return false;
	}

	// Re-import the pin default, let the caller mutate, then write the whole value back. A leaf sub-pin
	// nested under an instanced struct does not recompose into the pin's stored default.
	const FString DefaultValue = Pin->GetDefaultValue();
	FInstancedStruct MutablePinStruct;
	MutablePinStruct.InitializeAs(PinStruct);
	PinStruct->ImportText(*DefaultValue, MutablePinStruct.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, nullptr, PinStruct->GetName());

	TBindable* Bindable = InResolve(MutablePinStruct.GetMutableMemory(), PinStruct, InSite.PropertyPath);
	if (Bindable == nullptr)
	{
		return false;
	}
	InMutate(Bindable);

	URigVMNode* OwningNode = Pin->GetNode();
	URigVMGraph* OwningGraph = OwningNode ? OwningNode->GetGraph() : nullptr;
	if (URigVMController* Controller = OwningGraph ? GetController(OwningGraph) : nullptr)
	{
		FString ExportedNodeText;
		PinStruct->ExportText(ExportedNodeText, MutablePinStruct.GetMemory(), nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
		Controller->SetPinDefaultValue(Pin->GetPinPath(), ExportedNodeText, /*bResizeArrays*/ true, bSetupUndoRedo);
	}
	return true;
}

bool UUAFRigVMAssetEditorData::MutateBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableValueBase*)> InMutate, bool bSetupUndoRedo)
{
	return MutatePinBindableAtSite<FBindableValueBase>(InSite, &UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable, InMutate, bSetupUndoRedo);
}

bool UUAFRigVMAssetEditorData::MutateOutputBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableOutputBase*)> InMutate, bool bSetupUndoRedo)
{
	return MutatePinBindableAtSite<FBindableOutputBase>(InSite, &UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToOutputBindable, InMutate, bSetupUndoRedo);
}

void UUAFRigVMAssetEditorData::ValidateBindings(const FAnimNextRigVMAssetCompileContext& InContext) const
{
	using namespace UE::UAF::UncookedOnly;

	const UObject* ThisAsset = FUtils::GetAsset<UUAFRigVMAsset>(this);

	auto ReportBindingDiagnostic = [&InContext, this](const FUAFBindingSite& InSite, const FText& InMessageText, EMessageSeverity::Type InSeverity = EMessageSeverity::Warning)
	{
		const TInstancedStruct<FWorkspaceNavigationRequest> Navigation = InSite.BuildNavigationRequest ? InSite.BuildNavigationRequest() : FWorkspaceNavigationRequest::MakeForDetails(InSite.GetOwningObject(), InSite.PropertyPath);
		UObject* NavigationObject = Navigation.IsValid() ? Navigation.Get<FWorkspaceNavigationRequest>().NavigationObject.Get() : nullptr;
		if (NavigationObject != nullptr)
		{
			const TSharedRef<FTokenizedMessage> Message = FTokenizedMessage::Create(InSeverity);
			Message->AddToken(FTextToken::Create(InMessageText));
			Message->AddToken(FUAFNavigationToken::Create(NavigationObject, Navigation, FText::FromString(InSite.GetBindablePath())));
			HandleMessageFromCompiler(Message, true);
		}
		else if (InSeverity == EMessageSeverity::Error)
		{
			InContext.Error(const_cast<UObject*>(InSite.GetOwningObject()), LOCTEXT("BindingInvalidFallback", "{0} {1} @@"), InMessageText, FText::FromString(InSite.GetBindablePath()));
		}
		else
		{
			InContext.Warning(const_cast<UObject*>(InSite.GetOwningObject()), LOCTEXT("BindingInvalidFallback", "{0} {1} @@"), InMessageText, FText::FromString(InSite.GetBindablePath()));
		}
	};

	ForEachBindingProperty<FUAFOutputPropertyBinding>([&ReportBindingDiagnostic, ThisAsset](const FUAFOutputPropertyBinding& Binding, const FUAFBindingSite& Site)
	{
		const FAnimNextParamType Type = FBindableOutputBase::GetBindableOutputType(Site.GetBindableType(), Site.OwningOutput);
		const EBindingValidationResult Result = BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(Binding, Type, ThisAsset);
		if (Result != EBindingValidationResult::Valid)
		{
			const FText MessageText = FText::Format(LOCTEXT("InvalidOutputBinding", "Invalid write binding: {0}"), BindingPropertyUtils::Validation::ResultToText(Result));
			ReportBindingDiagnostic(Site, MessageText);
		}
	});

	// Variable / sub-property bindings, and bindable-hosted function sources.
	ForEachBindingProperty<FBindableValueBase>([&ReportBindingDiagnostic, ThisAsset](const FBindableValueBase& InBindable, const FUAFBindingSite& InSite)
	{
		const FUAFPropertyBinding* Binding = InBindable.GetBinding();
		if (Binding == nullptr)
		{
			return;
		}

		const FAnimNextParamType TargetType = FBindableValueBase::GetBindableValueType(InSite.GetBindableType(), &InBindable);
		FName ResolvedFunctionName;
		const EBindingValidationResult ValidationResult = BindingPropertyUtils::Validation::ValidatePropertyBinding(*Binding, TargetType, ThisAsset, &ResolvedFunctionName);
		if (ValidationResult != EBindingValidationResult::Valid)
		{
			// Prefer the resolved name if available otherwise fall back to the binding's stored (bind-time) label
			const FString SourceLabel = ResolvedFunctionName.IsNone() ? Binding->GetSourceLabel() : ResolvedFunctionName.ToString();
			const FText MessageText = FText::Format(LOCTEXT("BindingInvalid", "Binding '{0}': {1}"), FText::FromString(SourceLabel), BindingPropertyUtils::Validation::ResultToText(ValidationResult));
			ReportBindingDiagnostic(InSite, MessageText, BindingPropertyUtils::Validation::GetSeverity(ValidationResult));
		}
	});

	// Function calls outside a binding, such as the anim tree call function node.
	ForEachBindingProperty<FUAFFunctionCall>([&ReportBindingDiagnostic, ThisAsset](const FUAFFunctionCall& InCall, const FUAFBindingSite& InSite)
	{
		// A binding's function source is validated with its binding above
		const FProperty* SiteProperty = InSite.GetProperty();
		const bool bIsBindingSource = SiteProperty != nullptr && SiteProperty->GetOwnerStruct() == FUAFPropertyBinding::StaticStruct();
		if (bIsBindingSource || InCall.IsNone())
		{
			return;
		}

		FName ResolvedFunctionName;
		const EBindingValidationResult ValidationResult = BindingPropertyUtils::Validation::ValidateFunctionCall(InCall, ThisAsset, &ResolvedFunctionName);
		if (ValidationResult != EBindingValidationResult::Valid)
		{
			const FString SourceLabel = ResolvedFunctionName.IsNone() ? InCall.GetDebugName() : ResolvedFunctionName.ToString();
			const FText MessageText = FText::Format(LOCTEXT("FunctionCallInvalid", "Function call '{0}': {1}"), FText::FromString(SourceLabel), BindingPropertyUtils::Validation::ResultToText(ValidationResult));
			ReportBindingDiagnostic(InSite, MessageText, BindingPropertyUtils::Validation::GetSeverity(ValidationResult));
		}
	});

	// Backwards compat for standalone function references (trait CallFunction, StateTree RigVM task/condition)
	ForEachBindingProperty<FAnimNextFunctionReference>([&ReportBindingDiagnostic, ThisAsset](const FAnimNextFunctionReference& InReference, const FUAFBindingSite& InSite)
	{
		// A function call's reference is validated with its call or binding above
		const FProperty* SiteProperty = InSite.GetProperty();
		const bool bIsInFunctionCall = SiteProperty != nullptr && SiteProperty->GetOwnerStruct() == FUAFFunctionCall::StaticStruct();
		if (bIsInFunctionCall || InReference.IsNone())
		{
			return;
		}

		FName ResolvedFunctionName;
		const EBindingValidationResult ValidationResult = BindingPropertyUtils::Validation::ValidateFunctionReference(InReference, ThisAsset, &ResolvedFunctionName);
		if (ValidationResult != EBindingValidationResult::Valid)
		{
			// Prefer the resolved current name; fall back to the reference's stored bind-time debug name when unresolved.
			const FString SourceLabel = ResolvedFunctionName.IsNone() ? InReference.GetDebugName() : ResolvedFunctionName.ToString();
			const FText MessageText = FText::Format(LOCTEXT("BindingInvalid", "Binding '{0}': {1}"), FText::FromString(SourceLabel), BindingPropertyUtils::Validation::ResultToText(ValidationResult));
			ReportBindingDiagnostic(InSite, MessageText);
		}
	});

	// FBindableStruct with no valid StructClass/constant
	ForEachBindingProperty<FBindableStruct>([&ReportBindingDiagnostic](const FBindableStruct& InBindable, const FUAFBindingSite& InSite)
	{
		if (InBindable.GetStructClass() == nullptr && !InBindable.GetConstantValue().IsValid() && InBindable.GetBinding() == nullptr)
		{
			// Test for an array-parent-property, which could be holding the BindableStructType meta-tag instead
			const FProperty* SiteProperty = InSite.GetProperty();
			const FArrayProperty* OwningArray = SiteProperty ? SiteProperty->GetOwner<FArrayProperty>() : nullptr;
			const FProperty* MetaProperty = OwningArray ? OwningArray : SiteProperty;
			if (MetaProperty != nullptr && MetaProperty->HasMetaData(TEXT("BindableStructType")))
			{
				return;
			}

			const FText MessageText = LOCTEXT("BindableStructUnresolvedType", "Bindable struct has no struct type. Set its StructClass where the property is declared, or add meta=(BindableStructType=\"...\").");
			ReportBindingDiagnostic(InSite, MessageText);
		}
	});

	// FBindableEnum with no EnumClass (its int32 constant carries no type)
	ForEachBindingProperty<FBindableEnum>([&ReportBindingDiagnostic](const FBindableEnum& InBindable, const FUAFBindingSite& InSite)
	{
		if (InBindable.GetEnumClass() == nullptr && InBindable.GetBinding() == nullptr)
		{
			const FText MessageText = LOCTEXT("BindableEnumUnresolvedType", "Bindable enum has no enum type. Set its EnumClass where the property is declared.");
			ReportBindingDiagnostic(InSite, MessageText);
		}
	});
}

void UUAFRigVMAssetEditorData::BuildFunctionWrapperEventVariables(FAnimNextRigVMAssetCompileContext& InContext) const
{
	using namespace UE::UAF::UncookedOnly;
	
	for (const auto& Pair : InContext.FunctionHeaders)
	{
		const FAnimNextProgrammaticFunctionHeader& ProgrammaticFunctionHeader = Pair.Value;
		const FRigVMGraphFunctionHeader& FunctionHeader = ProgrammaticFunctionHeader.FunctionHeader;

		// Don't generate internal variables for functions we don't own. we will get those via shared variables
		if (FunctionHeader.GetFunctionHostObject() != this)
		{
			continue;
		}

		for (const FRigVMGraphFunctionArgument& Argument : FunctionHeader.Arguments)
		{
			// Don't create internal variables for execution IO, visible only, or hidden pins. Those types do not need variable nodes in the graph.
			if (Argument.Direction == ERigVMPinDirection::Input || Argument.Direction == ERigVMPinDirection::Output)
			{
				if (Argument.IsValid())
				{
					if (Argument.bIsInputVariable)
					{
						continue;
					}
				
					FRigVMGraphFunctionArgument InternallyNamedArgument = Argument;
					FName InternalArgName = FName(FUtils::MakeFunctionWrapperVariableName(FunctionHeader.Name, Argument.Name));
					FName SanitizedInternalArgName = FRigVMPropertyDescription::SanitizeName(InternalArgName);
					InternallyNamedArgument.Name = SanitizedInternalArgName;
					InContext.ProgrammaticVariables.Add(FAnimNextProgrammaticVariable::FromRigVMGraphFunctionArgument(InternallyNamedArgument));
				}
			}
		}
	}
}

void UUAFRigVMAssetEditorData::BuildFunctionWrapperEvents(FAnimNextRigVMAssetCompileContext& InContext, const FRigVMCompileSettings& InSettings)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	Asset->FunctionData.Reset();

	FRigVMClient* VMClient = GetRigVMClient();

	// Create all shim events for our traits to call
	const bool bSetupUndoRedo = false;
	URigVMGraph* WrapperGraph = NewObject<URigVMGraph>(this, NAME_None, RF_Transient);
	URigVMController* Controller = VMClient->GetOrCreateController(WrapperGraph);
	FRigVMControllerNotifGuard NotifGuard(Controller);
	FRigVMControllerASTLinkCheckGuard LinkCheckGuard(Controller);

	// WrapperGraph never gets local/input variable declarations (no AddLocalVariable/AddInputArgument
	// calls below, and it has no entry node), and this loop only adds nodes that reference variables,
	// never variable declarations themselves - so Controller->GetAllVariables()'s result (used by
	// BindPinToVariable and by CanAddNode's variable-node validation, both called per loop iteration
	// below) is invariant for the whole function. Safe to cache for its duration.
	FRigVMControllerExternalVariablesGuard ExternalVariablesGuard(Controller);

	// No added event (to WrapperGraph) impacts any behaviour here which allows for using their cached set
	FRigVMControllerAllEventNamesGuard AllEventNamesGuard(Controller);
	bool bAddedWrapperEvent = true;
	TArray<FRigVMExternalVariable> ExternalVariables = Asset->GetExternalVariables();

	for (const auto& Pair : InContext.FunctionHeaders)
	{
		const FAnimNextProgrammaticFunctionHeader& AnimNextFunctionHeader = Pair.Value;
		// Controller needs to notify the AST of variable changes to make new links
		constexpr bool bSuspendNotificationForInternalVariables = false;
		FRigVMControllerNotifGuard VarNotifGuard(Controller, bSuspendNotificationForInternalVariables);

		const FRigVMGraphFunctionHeader& FunctionHeader = AnimNextFunctionHeader.FunctionHeader;

		URigVMLibraryNode* LibraryNode = FunctionHeader.LibraryPointer.ResolveLibraryNode<URigVMLibraryNode>(true);
		if(LibraryNode == nullptr)
		{
			InSettings.ReportError(FString::Printf(TEXT("Could not find function '%s'"), *FunctionHeader.Name.ToString()));
			continue;
		}

		// Create user-defined entry point
		FString WrapperEventName = FUtils::MakeFunctionWrapperEventName(FunctionHeader.Name);
		URigVMUnitNode* EventNode = Controller->AddUnitNode(FRigVMFunction_UserDefinedEvent::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FunctionHeader.Name.ToString(), bSetupUndoRedo);
		if(EventNode == nullptr)
		{
			InSettings.ReportError(FString::Printf(TEXT("Could not spawn event node for function '%s'"), *FunctionHeader.Name.ToString()));
			continue;
		}
		URigVMPin* EventNamePin = EventNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_UserDefinedEvent, EventName));
		if(EventNamePin == nullptr)
		{
			InSettings.ReportError(FString::Printf(TEXT("Could not find custom event name pin")));
			continue;
		}
		Controller->SetPinDefaultValue(EventNamePin->GetPinPath(), WrapperEventName, true, bSetupUndoRedo);

		// Call function
		URigVMFunctionReferenceNode* FunctionNode = Controller->AddFunctionReferenceNode(LibraryNode, FVector2D::ZeroVector, FunctionHeader.Name.ToString(), bSetupUndoRedo);
		if(FunctionNode == nullptr)
		{
			InSettings.ReportError(FString::Printf(TEXT("Could not spawn function node for function '%s'"), *FunctionHeader.Name.ToString()));
			continue;
		}

		if (!ExternalVariables.IsEmpty())
		{
			for (const URigVMPin* Pin : FunctionNode->GetPins())
			{
				if (!Pin->IsDefinedAsInputVariable())
				{
					continue;
				}
				Controller->BindPinToVariable(Pin->GetPinPath(), Pin->GetName());
			}
		}

		// Link up Execute nodes if needed, function may be pure & lack an input pin
		URigVMPin* CurrentExecuteOutputPin = EventNode->FindPin(FRigVMStruct::ExecuteContextName.ToString());
		URigVMPin* ExecuteInputPin = FunctionNode->FindPin(FRigVMStruct::ExecuteContextName.ToString());
		if (ExecuteInputPin && !Controller->AddLink(CurrentExecuteOutputPin, ExecuteInputPin, bSetupUndoRedo))
		{
			InSettings.ReportError(FString::Printf(TEXT("Could not link execute pins for function '%s'"), *FunctionHeader.Name.ToString()));
			continue;
		}

		// Update current execute pin, RigVM doesn't have a concept of input / output execute pins, just one execute content pin used for both
		CurrentExecuteOutputPin = ExecuteInputPin ? ExecuteInputPin : CurrentExecuteOutputPin;

		// Generate & link input arguments, also generate result variable node but link later
		TArray<uint32> ArgIndexAndDirectionValues;
		TArray<FName> ArgNames;
		for (const FRigVMGraphFunctionArgument& Argument : FunctionHeader.Arguments)
		{
			// Execution context is captured as arg pins, skip those for internal variable gen
			if (Argument.Direction == ERigVMPinDirection::IO || !Argument.IsValid() || Argument.bIsInputVariable)
			{
				continue;
			}

			bool bIsGetter = Argument.Direction == ERigVMPinDirection::Input;
			FName InternalArgName = FName(FUtils::MakeFunctionWrapperVariableName(FunctionHeader.Name, Argument.Name));
			FName SanitizedInternalArgName = FRigVMPropertyDescription::SanitizeName(InternalArgName);
			int32 VariableIndex = ExternalVariables.IndexOfByPredicate([&SanitizedInternalArgName](const FRigVMExternalVariable& InVariable)
			{
				return InVariable.GetName() == SanitizedInternalArgName;
			});

			if (VariableIndex == INDEX_NONE)
			{
				if (FunctionHeader.GetFunctionHostObject() != this)
				{
					InSettings.ReportError(FString::Printf(TEXT("Missing Shared Variables Reference to %s required for function %s"), FunctionHeader.GetFunctionHostObject() ? *FUtils::GetAsset(Cast<UUAFRigVMAssetEditorData>(FunctionHeader.GetFunctionHostObject().GetObject()))->GetFName().ToString() : TEXT("None"), *FunctionHeader.Name.ToString()));
				}
				else
				{
					InSettings.ReportError(FString::Printf(TEXT("Failed to link internal variable param node to function: %s -> %s"), *Argument.Name.ToString(), *FunctionHeader.Name.ToString()));
				}

				continue;
			}

			// Store index and direction as uint32, API uses FArgumentIndexAndDirection as return value(s)
			ArgIndexAndDirectionValues.Add(FArgumentIndexAndDirection(VariableIndex, bIsGetter).GetValue());
			ArgNames.Add(Argument.Name);

			if (bIsGetter)
			{
				URigVMVariableNode* FunctionParamVariableNode = Controller->AddVariableNode(SanitizedInternalArgName
					, Argument.CPPType.ToString()
					, Argument.CPPTypeObject.Get()
					, bIsGetter
					, Argument.DefaultValue
					, FVector2D::ZeroVector
					, SanitizedInternalArgName.ToString()
					, bSetupUndoRedo);

				if (!FunctionParamVariableNode)
				{
					InSettings.ReportError(FString::Printf(TEXT("Failed to add internal variable node for param: %s, var: %s"), *FunctionHeader.Name.ToString(), *InternalArgName.ToString()));
					return;
				}

				// Link Param Pins
				URigVMPin* ParamValuePin = FunctionParamVariableNode->GetValuePin();
				URigVMPin* FunctionArgumentPin = FunctionNode->FindPin(Argument.Name.ToString());
				if (!Controller->AddLink(ParamValuePin, FunctionArgumentPin, bSetupUndoRedo))
				{
					InSettings.ReportError(FString::Printf(TEXT("Failed to link internal variable param node to function: %s -> %s"), *GetNameSafe(ParamValuePin), *GetNameSafe(FunctionArgumentPin)));
					return;
				}
			}

			if (!bIsGetter)
			{
				
				URigVMVariableNode* FunctionResultVariableNode = Controller->AddVariableNode(SanitizedInternalArgName
					, Argument.CPPType.ToString()
					, Argument.CPPTypeObject.Get()
					, bIsGetter
					, Argument.DefaultValue
					, FVector2D::ZeroVector
					, SanitizedInternalArgName.ToString()
					, bSetupUndoRedo);

				if (!FunctionResultVariableNode)
				{
					InSettings.ReportError(FString::Printf(TEXT("Failed to add internal variable node for result: %s, var: %s"), *FunctionHeader.Name.ToString(), *InternalArgName.ToString()));
					return;
				}

				// Link Result pins
				URigVMPin* FunctionResultPin = FunctionNode->FindPin(Argument.Name.ToString());
				URigVMPin* ResultValuePin = FunctionResultVariableNode->GetValuePin();
				if (!Controller->AddLink(FunctionResultPin, ResultValuePin, bSetupUndoRedo))
				{
					InSettings.ReportError(FString::Printf(TEXT("Failed to link internal variable result node to function: %s -> %s"), *GetNameSafe(FunctionResultPin), *GetNameSafe(ResultValuePin)));
					return;
				}

				// Link Result Execute pins
				URigVMPin* ResultExecuteInputPin = FunctionResultVariableNode->FindPin(FRigVMStruct::ExecuteContextName.ToString());
				if (!Controller->AddLink(CurrentExecuteOutputPin, ResultExecuteInputPin, bSetupUndoRedo))
				{
					InSettings.ReportError(FString::Printf(TEXT("Failed to link execute pins for variable result node: %s -> %s"), *GetNameSafe(CurrentExecuteOutputPin), *GetNameSafe(ResultExecuteInputPin)));
					return;
				}

				// Update current execute pin, RigVM doesn't have a concept of input / output execute pins, just one execute content pin used for both
				CurrentExecuteOutputPin = ResultExecuteInputPin;
			}
		}

		bAddedWrapperEvent = true;

		FAnimNextRigVMFunctionData FunctionData;
		// Function identity Guid, not Variant.Guid — variant Guids are shared across variants of the same function.
		FunctionData.FunctionGuid = FunctionHeader.LibraryPointer.GetGuid();
		FunctionData.Name = FunctionHeader.Name;
		FunctionData.EventName = FName(*WrapperEventName);
		FunctionData.bIsPublic = AnimNextFunctionHeader.bIsPublic;
		FunctionData.ArgumentIndexAndDirections = MoveTemp(ArgIndexAndDirectionValues);
		FunctionData.ArgNames = MoveTemp(ArgNames);
		Asset->FunctionData.Add(MoveTemp(FunctionData));
	}

	if(bAddedWrapperEvent)
	{
		InContext.ProgrammaticGraphs.Add(WrapperGraph);
	}
}

void UUAFRigVMAssetEditorData::RecompileVM()
{
	using namespace UE::UAF::UncookedOnly;

	if (bIsCompiling)
	{
		return;
	}

	TGuardValue<bool> CompilingGuard(bIsCompiling, true);

	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::RecompileVM);

	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(Asset);

	VMCompileSettings.SetExecuteContextStruct(FAnimNextExecuteContext::StaticStruct());
	FRigVMCompileSettings Settings = (bCompileInDebugMode) ? FRigVMCompileSettings::Fast(VMCompileSettings.GetExecuteContextStruct()) : VMCompileSettings;
	Settings.SurpressInfoMessages = false;
	Settings.bWarnAboutDuplicateEvents = true;
	Settings.ASTSettings.ReportDelegate.BindUObject(this, &UUAFRigVMAssetEditorData::HandleReportFromCompiler);

	Asset->VMRuntimeSettings = VMRuntimeSettings;
	Asset->Components.Empty();
	Asset->CachedExternalVariables.Reset();
	
	bDisplayCompilePIEWarning = true;

	OnPreCompileAsset(Settings);

	CachedExports.Reset();  // asset variables and other tags will be updated at the end by AssetRegistry->AssetUpdateTags

	bWarningsDuringCompilation = false;
	bErrorsDuringCompilation = false;
	bHasCompiledVariables = false;
	LastCompileMessages.Reset();

	RigGraphDisplaySettings.MinMicroSeconds = RigGraphDisplaySettings.LastMinMicroSeconds = DBL_MAX;
	RigGraphDisplaySettings.MaxMicroSeconds = RigGraphDisplaySettings.LastMaxMicroSeconds = (double)INDEX_NONE;

	FAnimNextRigVMAssetCompileContext CompileContext = { this };
	{
		TGuardValue<bool> ReentrantGuardSelf(bSuspendModelNotificationsForSelf, true);
		TGuardValue<bool> ReentrantGuardOthers(RigVMClient.bSuspendModelNotificationsForOthers, true);

		FUtils::RecreateVM(Asset);

		GatherDefaultComponents(Asset);

		{
			FAnimNextGetFunctionHeaderCompileContext GetFunctionHeaderCompileContext(CompileContext);
			BuildFunctionHeadersContext(Settings, GetFunctionHeaderCompileContext);
			OnPreCompileGetProgrammaticFunctionHeaders(Settings, GetFunctionHeaderCompileContext);
		}

		ValidateBindings(CompileContext);

		BuildFunctionWrapperEventVariables(CompileContext);

		{
			FAnimNextGetVariableCompileContext GetVariableCompileContext(CompileContext);
			BuildProgrammaticVariablesContext(Settings, GetVariableCompileContext);
			FUtils::CompileVariables(Settings, Asset, GetVariableCompileContext);
			OnPostCompileVariables(Settings, GetVariableCompileContext);
		}

		BuildFunctionWrapperEvents(CompileContext, Settings);

		{
			FAnimNextGetGraphCompileContext GetGraphCompileContext(CompileContext);
			OnPreCompileGetProgrammaticGraphs(Settings, GetGraphCompileContext);
		}

		for(URigVMGraph* ProgrammaticGraph : CompileContext.ProgrammaticGraphs)
		{
			check(ProgrammaticGraph != nullptr);
		}

		FRigVMClient* VMClient = GetRigVMClient();

		CompileContext.AllGraphs = VMClient->GetAllModels(false, false);
		CompileContext.AllGraphs.Append(CompileContext.ProgrammaticGraphs);

		{
			FAnimNextProcessGraphCompileContext ProcessGraphCompileContext(CompileContext);
			OnPreCompileProcessGraphs(Settings, ProcessGraphCompileContext);
		}

		ValidateInputVariableWrites(CompileContext.ProgrammaticGraphs);

		// Errors skip bytecode generation; the VM stays in its reset no-op state.
		if(!bErrorsDuringCompilation && CompileContext.AllGraphs.Num() > 0)
		{
			URigVMController* Controller = VMClient->GetOrCreateController(CompileContext.AllGraphs[0]);

			URigVMCompiler* Compiler = URigVMCompiler::StaticClass()->GetDefaultObject<URigVMCompiler>();

			// External variables include Input-scope variables. The def set the VM re-syncs to
			// on Initialize must match the operand layout of the bytecode.
			Compiler->Compile(Settings, CompileContext.AllGraphs, Controller, Asset->VM, Asset->ExtendedExecuteContext, Asset->GetExternalVariables(), &PinToOperandMap);
		}

		// Initialize right away, in packaged builds we initialize during PostLoad
		Asset->VM->Initialize(Asset->ExtendedExecuteContext);
		Asset->GenerateUserDefinedDependenciesData(Asset->ExtendedExecuteContext);
		Asset->GenerateRequiredPluginsData(true /* filter self references */);

		// Notable difference with vanilla RigVM host behavior - we init the VM here at the moment as we only have one 'instance'
		Asset->InitializeVM(FRigUnit_AnimNextBeginExecution::EventName);

		if (bErrorsDuringCompilation)
		{
			if(Settings.SurpressErrors)
			{
				Settings.Reportf(EMessageSeverity::Info, Asset, TEXT("Compilation Errors may be suppressed for AnimNext asset: %s. See VM Compile Settings for more Details"), *Asset->GetName());
			}
		}

		SetVMRecompilationRequired(false);
		bVMRecompilationRequested = false;

		if(Asset->VM)
		{
			RigVMCompiledEvent.Broadcast(Asset, Asset->VM, Asset->ExtendedExecuteContext);
		}

#if WITH_EDITOR
		// Display programmatic graphs
		if(CVarDumpProgrammaticGraphs.GetValueOnGameThread())
		{
			FUtils::OpenProgrammaticGraphs(this, CompileContext.ProgrammaticGraphs);
		}
		else
#endif
		{
			RemoveProgrammaticGraphs(CompileContext.ProgrammaticGraphs);
		}

		RemoveTransientGraphs(CompileContext.AllGraphs);

		OnPostCompileCleanup(Settings);

#if WITH_EDITOR
		//	RefreshBreakpoints(EditorData);
#endif

		// Refresh CachedExports
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->AssetUpdateTags(Asset, EAssetRegistryTagsCaller::Fast);
		}
	}

	checkf(bHasCompiledVariables, TEXT("Asset variables are expected to be compiled as part of compilation process"));
}

void UUAFRigVMAssetEditorData::GatherDefaultComponents(UUAFRigVMAsset* InAsset)
{
	TArray<TInstancedStruct<FUAFAssetInstanceComponent>> DefaultComponents;

	// Ensure we add our script component
	DefaultComponents.Add(TInstancedStruct<FUAFRigVMComponent>::Make());

	DefaultComponents.Add(TInstancedStruct<FUAFMeshTransformComponent>::Make());

	// Gather any required components from node metadata
	FRigVMClient* VMClient = GetRigVMClient();
	for(const URigVMGraph* Graph : VMClient->GetAllModels(false, false))
	{
		for(URigVMNode* Node : Graph->GetNodes())
		{
			URigVMTemplateNode* TemplateNode = Cast<URigVMTemplateNode>(Node);
			if(TemplateNode == nullptr)
			{
				continue;
			}

			UScriptStruct* Struct = TemplateNode->GetScriptStruct();
			if(Struct == nullptr)
			{
				continue;
			}

			static FName Metadata_RequiredComponents("RequiredComponents");
			FString ComponentsString = Struct->GetMetaData(Metadata_RequiredComponents);
			if(ComponentsString.Len() == 0)
			{
				continue;
			}

			UE::String::ParseTokens(ComponentsString, TEXT(','), [this, &DefaultComponents](FStringView InToken)
			{
				FString StructName(InToken);
				UScriptStruct* ComponentStruct = FindFirstObject<UScriptStruct>(*StructName);
				if(ComponentStruct && !DefaultComponents.ContainsByPredicate([ComponentStruct](const TInstancedStruct<FUAFAssetInstanceComponent>& InComponent){ return InComponent.GetScriptStruct() == ComponentStruct; }))
				{
					TInstancedStruct<FUAFAssetInstanceComponent> NewComponent;
					NewComponent.InitializeAsScriptStruct(ComponentStruct);
					DefaultComponents.Add(MoveTemp(NewComponent));
				}
			});
		}
	}

	// Filter components we no longer need
	Components.RemoveAll([&DefaultComponents](const TInstancedStruct<FUAFAssetInstanceComponent>& InComponent)
	{
		return !DefaultComponents.ContainsByPredicate([&InComponent](const TInstancedStruct<FUAFAssetInstanceComponent>& InDefaultComponent)
			{
				return InDefaultComponent.GetScriptStruct() == InComponent.GetScriptStruct();
			});
	});

	// Add any new components
	for (TInstancedStruct<FUAFAssetInstanceComponent>& DefaultComponent : DefaultComponents)
	{
		if(!Components.ContainsByPredicate([&DefaultComponent](const TInstancedStruct<FUAFAssetInstanceComponent>& InComponent)
			{
				return DefaultComponent.GetScriptStruct() == InComponent.GetScriptStruct();
			}))
		{
			Components.Add(MoveTemp(DefaultComponent));
		}
	}

	// Add additional components added by the user
	for (const TInstancedStruct<FUAFAssetInstanceComponent>& AdditionalComponent : AdditionalComponents)
	{
		if (AdditionalComponent.IsValid() && !Components.ContainsByPredicate([&AdditionalComponent](const TInstancedStruct<FUAFAssetInstanceComponent>& InComponent)
			{
				return AdditionalComponent.GetScriptStruct() == InComponent.GetScriptStruct();
			}))
		{
			Components.Add(AdditionalComponent);
		}
	}

	// Copy to the asset
	InAsset->Components = Components;
}

void UUAFRigVMAssetEditorData::RemoveProgrammaticGraphs(TArrayView<URigVMGraph*> InGraphs)
{
	FRigVMClient* VMClient = GetRigVMClient();
	
	for(URigVMGraph* Graph : InGraphs)
	{
		VMClient->RemoveController(Graph);
		Graph->Rename(nullptr, GetTransientPackage(), REN_AllowPackageLinkerMismatch | REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
	}
}

void UUAFRigVMAssetEditorData::RemoveTransientGraphs(TArrayView<URigVMGraph*> InGraphs)
{
	FRigVMClient* VMClient = GetRigVMClient();
	
	for(URigVMGraph* Graph : InGraphs)
	{
		if(Graph->HasAnyFlags(RF_Transient))
		{
			VMClient->RemoveController(Graph);
			Graph->Rename(nullptr, GetTransientPackage(), REN_AllowPackageLinkerMismatch | REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
		}
	}
}

void UUAFRigVMAssetEditorData::HandleRemoveNotify(UObject* InAsset, const FString& InFindString, bool bFindWholeWord, ESearchCase::Type InSearchCase)
{
	UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InAsset);
	if(Asset == nullptr)
	{
		return;
	}

	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	if(EditorData == nullptr)
	{
		return;
	}

	URigVMController* Controller = EditorData->GetController();
	Controller->OpenUndoBracket(LOCTEXT("RemoveNotifyEvents", "Remove Notify Events").ToString());

	for(TObjectPtr<URigVMGraph> Model : EditorData->RigVMClient.GetModels())
	{
		for(URigVMNode* Node : Model->GetNodes())
		{
			if(URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
			{
				if(UnitNode->GetScriptStruct()->IsChildOf(FRigVMFunction_UserDefinedEvent::StaticStruct()))
				{
					URigVMPin* Pin = UnitNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_UserDefinedEvent, EventName));
					FString EventNameString = Pin->GetDefaultValue();
					if( (bFindWholeWord && EventNameString.Equals(InFindString, InSearchCase)) ||
						(!bFindWholeWord && EventNameString.Contains(InFindString, InSearchCase)))
					{
						Controller->RemoveNode(Node, true, true);
					}
				}
			}
		}
	}

	Controller->CloseUndoBracket();
}

void UUAFRigVMAssetEditorData::HandleReplaceNotify(UObject* InAsset, const FString& InFindString, const FString& InReplaceString, bool bFindWholeWord, ESearchCase::Type InSearchCase)
{
	UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InAsset);
	if(Asset == nullptr)
	{
		return;
	}

	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
	if(EditorData == nullptr)
	{
		return;
	}

	URigVMController* Controller = EditorData->GetController();
	Controller->OpenUndoBracket(LOCTEXT("ReplaceNotifyEvents", "Replace Notify Events").ToString());

	for(TObjectPtr<URigVMGraph> Model : EditorData->RigVMClient.GetModels())
	{
		for(URigVMNode* Node : Model->GetNodes())
		{
			if(URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
			{
				if(UnitNode->GetScriptStruct()->IsChildOf(FRigVMFunction_UserDefinedEvent::StaticStruct()))
				{
					URigVMPin* Pin = UnitNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_UserDefinedEvent, EventName));
					FString EventNameString = Pin->GetDefaultValue();
					if( (bFindWholeWord && EventNameString.Equals(InFindString, InSearchCase)) ||
						(!bFindWholeWord && EventNameString.Contains(InFindString, InSearchCase)))
					{
						const FString NewName = EventNameString.Replace(*InFindString, *InReplaceString, InSearchCase);
						Controller->SetPinDefaultValue(Pin->GetPinPath(), NewName, true, true, false, true);
					}
				}
			}
		}
	}

	Controller->CloseUndoBracket();
}

bool UUAFRigVMAssetEditorData::IsDirtyForRecompilation() const
{
	if(bVMRecompilationRequired)
	{
		return true;
	}

	bool bDependencyDirty = false;
	ForEachEntryOfType<UUAFSharedVariablesEntry>([&bDependencyDirty](UUAFSharedVariablesEntry* InEntry)
	{
		if(InEntry->Asset)
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InEntry->Asset.Get());
			if(EditorData->IsDirtyForRecompilation())
			{
				bDependencyDirty = true;
				return false;
			}
		}
		return true;
	});

	return bDependencyDirty;
}

void UUAFRigVMAssetEditorData::RecompileVMIfRequired()
{
	if (bVMRecompilationRequired)
	{
		RecompileVM();
	}
}

void UUAFRigVMAssetEditorData::RequestAutoVMRecompilation()
{
	SetVMRecompilationRequired(true);
	if (bAutoRecompileVM && VMRecompilationBracket == 0)
	{
		RecompileVMIfRequired();
	}
}

void UUAFRigVMAssetEditorData::SetVMRecompilationRequired(bool bInIsRequired)
{
	if (bInIsRequired != bVMRecompilationRequired)
	{
		bVMRecompilationRequired = bInIsRequired;
		RecompileRequiredChangedEvent.Broadcast();
	}
}

void UUAFRigVMAssetEditorData::SetAutoVMRecompile(bool bAutoRecompile)
{
	if (bAutoRecompileVM != bAutoRecompile)
	{
		bAutoRecompileVM = bAutoRecompile;
		MarkPackageDirty();
	}
}

bool UUAFRigVMAssetEditorData::GetAutoVMRecompile() const
{
	return bAutoRecompileVM;
}

void UUAFRigVMAssetEditorData::IncrementVMRecompileBracket()
{
	VMRecompilationBracket++;
}

void UUAFRigVMAssetEditorData::DecrementVMRecompileBracket()
{
	if (VMRecompilationBracket == 1)
	{
		// We should only recompile when the asset is dirty and we have auto-compile enabled
		// or when a recompilation has been explicitly requested (e.g. clicking compile when auto-compile is disabled)
		if ((bAutoRecompileVM && bVMRecompilationRequired) || bVMRecompilationRequested)
		{
			RecompileVM();
		}

		VMRecompilationBracket = 0;

		if (InteractionBracketFinished.IsBound())
		{
			InteractionBracketFinished.Broadcast(this);
		}
	}
	else if (VMRecompilationBracket > 0)
	{
		VMRecompilationBracket--;
	}
}

void UUAFRigVMAssetEditorData::HandleModifiedEvent(ERigVMGraphNotifType InNotifType, URigVMGraph* InGraph, UObject* InSubject)
{
	// Skip any notifications we get while compiling (they can come from programmatic graph generation)
	if(bIsCompiling)
	{
		return;
	}
	
	bool bNotifForOthersPending = true;

	if (!bSuspendModelNotificationsForSelf)
	{
		switch(InNotifType)
		{
		case ERigVMGraphNotifType::InteractionBracketOpened:
			{
				IncrementVMRecompileBracket();
				break;
			}
		case ERigVMGraphNotifType::InteractionBracketClosed:
		case ERigVMGraphNotifType::InteractionBracketCanceled:
			{
				DecrementVMRecompileBracket();
				break;
			}
		case ERigVMGraphNotifType::NodeAdded:
			{
				if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
				{
					CreateEdGraphForCollapseNode(CollapseNode, false);
					break;
				}
				RequestAutoVMRecompilation();
				break;
			}
		case ERigVMGraphNotifType::NodeRemoved:
			{
				if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
				{
					bNotifForOthersPending = !RemoveEdGraphForCollapseNode(CollapseNode, true);
					break;
				}
				RequestAutoVMRecompilation();
				break;
			}
		case ERigVMGraphNotifType::NodeRenamed:
			{
				if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
				{
					FString NewNodePath = CollapseNode->GetNodePath(true /* recursive */);
					FString Left, Right = NewNodePath;
					URigVMNode::SplitNodePathAtEnd(NewNodePath, Left, Right);
					FString OldNodePath = CollapseNode->GetPreviousFName().ToString();
					if (!Left.IsEmpty())
					{
						OldNodePath = URigVMNode::JoinNodePath(Left, OldNodePath);
					}

					HandleRigVMGraphRenamed(GetRigVMClient(), OldNodePath, NewNodePath);

					if (UEdGraph* ContainedEdGraph = Cast<UEdGraph>(GetEditorObjectForRigVMGraph(CollapseNode->GetContainedGraph())))
					{
						UObject* Outer = FindEntryForRigVMGraph(CollapseNode->GetRootGraph());
						if (Outer == nullptr)
						{
							Outer = this; // function library graph has no entry
						}
						
						const FName SubGraphName = RigVMClient.GetUniqueName(Outer, *CollapseNode->GetEditorSubGraphName());
						ContainedEdGraph->Rename(*SubGraphName.ToString(), nullptr);
					}
				}
				break;
			}
		case ERigVMGraphNotifType::LinkAdded:
		case ERigVMGraphNotifType::LinkRemoved:
		case ERigVMGraphNotifType::PinArraySizeChanged:
		case ERigVMGraphNotifType::PinDirectionChanged:
			{
				RequestAutoVMRecompilation();
				break;
			}

		case ERigVMGraphNotifType::PinDefaultValueChanged:
			{
				// Cached AST only: GetRuntimeAST() builds one on demand, and this notification can arrive mid-RepopulatePinsOnNode where a
				// build over half-rebuilt nodes crashes. An absent AST has nothing to invalidate.
				const TSharedPtr<FRigVMParserAST> ExistingAST = InGraph->GetCachedRuntimeAST();
				if (ExistingAST.IsValid())
				{
					URigVMPin* RootPin = CastChecked<URigVMPin>(InSubject)->GetRootPin();
					FRigVMASTProxy RootPinProxy = FRigVMASTProxy::MakeFromUObject(RootPin);
					const FRigVMExprAST* Expression = ExistingAST->GetExprForSubject(RootPinProxy);
					if (Expression == nullptr)
					{
						InGraph->ClearAST();
					}
					else if (Expression->NumParents() > 1)
					{
						InGraph->ClearAST();
					}
				}

				RequestAutoVMRecompilation();	// We need to rebuild our metadata when a default value changes
				break;
			}
		case ERigVMGraphNotifType::PinAdded:
			{
				// Rebind function variable pins. Needed when a function impl has new referenced vars as it's new var arg pin will be unbound.
				RefreshFunctionImplementationGraphs();

				if (URigVMPin* Pin = Cast<URigVMPin>(InSubject))
				{
					if (Pin->IsTraitPin())
					{
						RequestAutoVMRecompilation();
					}
				}
				break;
			}
		case ERigVMGraphNotifType::PinRemoved:
			{
				RequestAutoVMRecompilation(); // can not check if it is a trait pin, as it has been already removed
				break;
			}
		case ERigVMGraphNotifType::PinCategoryChanged:
		case ERigVMGraphNotifType::PinCategoriesChanged:
			{
				RequestAutoVMRecompilation();
				break;
			}
		}
	}
	
	// if the notification still has to be sent...
	if (bNotifForOthersPending && !RigVMClient.bSuspendModelNotificationsForOthers)
	{
		if (RigVMGraphModifiedEvent.IsBound())
		{
			RigVMGraphModifiedEvent.Broadcast(InNotifType, InGraph, InSubject);
		}
	}
}

TSubclassOf<UAssetUserData> UUAFRigVMAssetEditorData::GetAssetUserDataClass() const
{
	return UAnimNextAssetWorkspaceAssetUserData::StaticClass();
}

TArray<UEdGraph*> UUAFRigVMAssetEditorData::GetAllEdGraphs() const
{
	TArray<UEdGraph*> Graphs;
	for(UUAFRigVMAssetEntry* Entry : Entries)
	{
		if(IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
		{
			// An entry has no EdGraph while its graph is removed, e.g. after undoing the graph's creation
			if(UEdGraph* EdGraph = GraphInterface->GetEdGraph())
			{
			Graphs.Add(EdGraph);
			EdGraph->GetAllChildrenGraphs(Graphs);
		}
	}
	}
	for (URigVMEdGraph* RigVMEdGraph : FunctionEdGraphs)
	{
		Graphs.Add(RigVMEdGraph);
		RigVMEdGraph->GetAllChildrenGraphs(Graphs);
	}

	return Graphs;
}

UUAFRigVMAssetEntry* UUAFRigVMAssetLibrary::FindEntry(UUAFRigVMAsset* InAsset, FName InName)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::FindEntry: Invalid asset supplied."));
		return nullptr;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->FindEntry(InName);
}

UUAFRigVMAssetEntry* UUAFRigVMAssetEditorData::FindEntry(FName InName) const
{
	if(InName == NAME_None)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::FindEntry: Invalid name supplied."));
		return nullptr;
	}

	const TObjectPtr<UUAFRigVMAssetEntry>* FoundEntry = Entries.FindByPredicate([InName](const UUAFRigVMAssetEntry* InEntry)
	{
		if (!InEntry)
		{
			return false;
		}

		return InEntry->GetEntryName() == InName;
	});

	return FoundEntry != nullptr ? *FoundEntry : nullptr;
}

TArray<UUAFRigVMAsset*> UUAFRigVMAssetEditorData::GetSharedVariablesAssets() const
{
	TArray<UUAFRigVMAsset*> Assets;
	ForEachEntryOfType<UUAFSharedVariablesEntry>([&Assets](const UUAFSharedVariablesEntry* InEntry)
	{
		if (const UUAFSharedVariables* SharedVariables = InEntry->GetAsset())
		{
			Assets.AddUnique(const_cast<UUAFSharedVariables*>(SharedVariables));
		}
		else if (const UUAFRigVMAsset* RigVMAsset = Cast<UUAFRigVMAsset>(InEntry->GetRigVMAsset().GetObject()))
		{
			Assets.AddUnique(const_cast<UUAFRigVMAsset*>(RigVMAsset));
		}
		return true;
	});
	return Assets;
}

bool UUAFRigVMAssetEditorData::AddCategory(const FString& CategoryName, bool bInSetupUndoRedo, bool bPrintPythonCommand)
{
	if (CategoryName.IsEmpty())
    {
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::AddCategory: Invalid empty category name provided.")));
		return false;
    }

	const int32 CategoryIndex = VariableAndFunctionCategories.IndexOfByKey(CategoryName);
	if(CategoryIndex != INDEX_NONE)
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::AddCategory: Already contains category with name %s."), *CategoryName));
		return false;
	}

	if (bInSetupUndoRedo)
	{
		Modify();
	}

	VariableAndFunctionCategories.Add(CategoryName);
	BroadcastModified(EAnimNextEditorDataNotifType::CategoryAdded, this);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.add_category('%s')"),
				 *CategoryName));
	}

	return true;
}

bool UUAFRigVMAssetEditorData::RenameCategory(const FString& OldName, const FString& NewName, bool bInSetupUndoRedo, bool bPrintPythonCommand)
{
	const int32 CategoryIndex = VariableAndFunctionCategories.IndexOfByKey(OldName);
	if (CategoryIndex == INDEX_NONE)
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorDataUUAFRigVMAssetEditorData::RenameCategory: Invalid existing category name provided (not found).")));
		return false;
	}
	
	if (bInSetupUndoRedo)
	{
		Modify();
	}

	VariableAndFunctionCategories[CategoryIndex] = NewName;

	for(UUAFRigVMAssetEntry* Entry : Entries)
	{
		if(UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			if (VariableEntry->GetVariableCategory() == OldName)
			{
				VariableEntry->SetVariableCategory(NewName, bInSetupUndoRedo);
			}
		}
	}
	
	BroadcastModified(EAnimNextEditorDataNotifType::CategoryChanged, this);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
			FString::Printf(TEXT("asset.rename_category('%s', '%s')"),
			 *OldName,
			 *NewName));
	}

	return true;
}

bool UUAFRigVMAssetEditorData::RemoveCategory(const FString CategoryName, bool bInSetupUndoRedo, bool bPrintPythonCommand)
{
	if (CategoryName.IsEmpty())
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::RemoveCategory: Invalid empty category name provided.")));
		return false;
	}

	const int32 CategoryIndex = VariableAndFunctionCategories.IndexOfByKey(CategoryName);
	if(CategoryIndex == INDEX_NONE)
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::RemoveCategory: Could not find category with name %s."), *CategoryName));
		return false;
	}

	if (bInSetupUndoRedo)
	{
		Modify();
	}

	VariableAndFunctionCategories.Remove(CategoryName);
	BroadcastModified(EAnimNextEditorDataNotifType::CategoryRemoved, this);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.remove_category('%s')"),
				 *CategoryName));
	}

	return true;
}

void UUAFRigVMAssetEditorData::PruneCategory(const FString& InCategory, bool bInSetupUndoRedo, bool bPrintPythonCommand)
{
	// Skip empty or non-existing categories
	if (InCategory.IsEmpty() || !VariableAndFunctionCategories.Contains(InCategory))
	{
		return;
	}

	// Nested categories are separate entries carrying the parent as a path prefix, so a populated child keeps its
	// parent alive - only remove when no variable sits in the category or any of its descendants.
	const FString ChildPrefix = InCategory + TEXT("|");
	for (const TObjectPtr<UUAFRigVMAssetEntry>& Entry : GetAllEntries())
	{
		if (const UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry.Get()))
		{
			const FString Category(VariableEntry->GetVariableCategory());
			if (Category == InCategory || Category.StartsWith(ChildPrefix))
			{
				return;
			}
		}
	}

	// Categories are shared by variables AND functions (VariableAndFunctionCategories), so a function still sitting in the
	// category (or a descendant) must keep it alive too - functions are library nodes, checked via GetNodeCategory.
	if (const URigVMFunctionLibrary* FunctionLibrary = GetLocalFunctionLibrary())
	{
		for (const URigVMLibraryNode* FunctionNode : FunctionLibrary->GetFunctions())
		{
			if (FunctionNode == nullptr)
			{
				continue;
			}

			const FString FunctionCategory = FunctionNode->GetNodeCategory();
			if (FunctionCategory == InCategory || FunctionCategory.StartsWith(ChildPrefix))
			{
				return;
			}
		}
	}

	RemoveCategory(InCategory, bInSetupUndoRedo, bPrintPythonCommand);
}

void UUAFRigVMAssetEditorData::ReorderCategory(const FString& CategoryName, const FString& BeforeCategoryName, bool bInSetupUndoRedo, bool bPrintPythonCommand)
{
	const int32 CategoryIndex = VariableAndFunctionCategories.IndexOfByKey(CategoryName);
	if (CategoryIndex == INDEX_NONE)
	{
		return;
	}
	
	const int32 BeforeCategoryIndex = VariableAndFunctionCategories.IndexOfByKey(BeforeCategoryName);
	if (BeforeCategoryIndex == INDEX_NONE)
	{
		return;
	}

	if (BeforeCategoryIndex == CategoryIndex)
	{
		return;
	}

	if (bInSetupUndoRedo)
	{
		Modify();
	}

	VariableAndFunctionCategories.RemoveAt(CategoryIndex);
	
	int32 NewCategoryIndex = 0;

	// Moving up
	if (CategoryIndex > BeforeCategoryIndex)
	{
		// RemoveAt didn't have any impact
		NewCategoryIndex = FMath::Max(BeforeCategoryIndex, 0);
	}
	else
	{
		// RemoveAt means insertion index has to be offset by 1
		NewCategoryIndex = FMath::Max(BeforeCategoryIndex - 1, 0);
	}
	
	VariableAndFunctionCategories.Insert(CategoryName, NewCategoryIndex);

	BroadcastModified(EAnimNextEditorDataNotifType::CategoryChanged, this);
}

void UUAFRigVMAssetEditorData::ReorderVariable(UAnimNextVariableEntry* VariableEntry, const UAnimNextVariableEntry* BeforeVariableEntry, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	const int32 VariableEntryIndex = Entries.IndexOfByKey(VariableEntry);
	if (VariableEntryIndex == INDEX_NONE)
	{
		return;
	}
	
	const int32 BeforeVariableEntryIndex = Entries.IndexOfByKey(BeforeVariableEntry);
	if (BeforeVariableEntryIndex == INDEX_NONE)
	{
		return;
	}

	if (BeforeVariableEntryIndex == VariableEntryIndex)
	{
		return;
	}

	if (bSetupUndoRedo)
	{
		Modify();
	}

	RemoveEntryInternal(VariableEntry);

	int32 NewVariableEntryIndex = 0;

	// Moving up
	if (VariableEntryIndex > BeforeVariableEntryIndex)
	{
		// RemoveAt didn't have any impact
		NewVariableEntryIndex = FMath::Max(BeforeVariableEntryIndex, 0);
	}
	else
	{
		// RemoveAt means insertion index has to be offset by 1
		NewVariableEntryIndex = FMath::Max(BeforeVariableEntryIndex - 1, 0);
	}
	
	InsertEntryInternal(VariableEntry, NewVariableEntryIndex);

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAdded, VariableEntry);
}

bool UUAFRigVMAssetLibrary::RemoveEntry(UUAFRigVMAsset* InAsset, UUAFRigVMAssetEntry* InEntry,  bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::RemoveEntry: Invalid asset supplied."));
		return false;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->RemoveEntry(InEntry, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetEditorData::RemoveEntry(UUAFRigVMAssetEntry* InEntry, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if(InEntry == nullptr)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::RemoveEntry: Invalid entry supplied."));
		return false;
	}
	
	TObjectPtr<UUAFRigVMAssetEntry>* EntryToRemovePtr = Entries.FindByKey(InEntry);
	if(EntryToRemovePtr == nullptr)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::RemoveEntry: Asset does not contain the supplied entry."));
		return false;
	}

	if(bSetupUndoRedo)
	{
		Modify();
	}

	// Remove from internal array
	UUAFRigVMAssetEntry* EntryToRemove = *EntryToRemovePtr;

	if (bSetupUndoRedo)
	{
		EntryToRemove->Modify();
	}

	bool bResult = true;
	if(const IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(EntryToRemove))
	{
		// Remove any graphs
		if(URigVMGraph* RigVMGraph = GraphInterface->GetRigVMGraph())
		{
			TGuardValue<bool> EnablePythonPrint(bSuspendPythonMessagesForRigVMClient, !bPrintPythonCommand);
			TGuardValue<bool> DisableAutoCompile(bAutoRecompileVM, false);
			bResult = RigVMClient.RemoveModel(RigVMGraph->GetNodePath(), bSetupUndoRedo);
		}
	}

	RemoveEntryInternal(EntryToRemove);
	RefreshExternalModels();

	// Keep transacted entries alive so undo can restore them after garbage collection.
	if (!bSetupUndoRedo)
	{
	EntryToRemove->MarkAsGarbage();
	}

	BroadcastModified(EAnimNextEditorDataNotifType::EntryRemoved, this);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.remove_entry(asset.find_entry('%s'))"),
				*InEntry->GetEntryName().ToString()));
	}

	return bResult;
}

bool UUAFRigVMAssetLibrary::RemoveEntries(UUAFRigVMAsset* InAsset, const TArray<UUAFRigVMAssetEntry*>& InEntries,  bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::RemoveEntries: Invalid asset supplied."));
		return false;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->RemoveEntries(InEntries, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetEditorData::RemoveEntries(TConstArrayView<UUAFRigVMAssetEntry*> InEntries, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	bool bResult = false;
	{
		TGuardValue<bool> DisableEditorDataNotifications(bSuspendEditorDataNotifications, true);
		TGuardValue<bool> DisableAutoCompile(bAutoRecompileVM, false);
		for(UUAFRigVMAssetEntry* Entry : InEntries)
		{
			bResult |= RemoveEntry(Entry, bSetupUndoRedo, false);
		}
	}

	BroadcastModified(EAnimNextEditorDataNotifType::EntryRemoved, this);

	if (bPrintPythonCommand)
	{

		FString ArrayStr = TEXT("[");
		for (int32 Index = 0; Index < InEntries.Num(); ++Index)
		{
			ArrayStr += TEXT("asset.find_entry('") + InEntries[Index]->GetEntryName().ToString() + TEXT("')");
			if (Index < InEntries.Num() - 1)
			{
				ArrayStr += TEXT(", ");
			}
		}
		ArrayStr += TEXT("]");


		RigVMPythonUtils::Print(GetName(), 
							FString::Printf(TEXT("asset.remove_entries(%s)"),
											*ArrayStr));
	}

	return bResult;
}

bool UUAFRigVMAssetLibrary::RemoveAllEntries(UUAFRigVMAsset* InAsset, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::RemoveAllEntries: Invalid asset supplied."));
		return false;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->RemoveAllEntries(bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetEditorData::RemoveAllEntries(bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	bool bResult = false;
	{
		TGuardValue<bool> DisableEditorDataNotifications(bSuspendEditorDataNotifications, true);
		TGuardValue<bool> DisableAutoCompile(bAutoRecompileVM, false);
		TArray<UUAFRigVMAssetEntry*> EntriesCopy = Entries; 
		for(UUAFRigVMAssetEntry* Entry : EntriesCopy)
		{
			bResult |= RemoveEntry(Entry, bSetupUndoRedo, false);
		}
	}

	BroadcastModified(EAnimNextEditorDataNotifType::EntryRemoved, this);


	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(), 
							FString::Printf(TEXT("asset.remove_all_entries()")));
	}

	return bResult;
}

FAnimNextGetFunctionHeaderCompileContext UUAFRigVMAssetEditorData::GetFunctionHeaderContext(const FRigVMCompileSettings& InSettings, FAnimNextRigVMAssetCompileContext& InCompileContext) const
{
	// Since the compile context is a reference it must be set in advance by the caller. If we created it we would return a ref to a temp.
	ensureMsgf(this == InCompileContext.OwningAssetEditorData, TEXT("Crossing RigVM asset with a different asset's compile context. Expect incorrect memory layout / variable generation"));

	FAnimNextGetFunctionHeaderCompileContext GetFunctionHeaderCompileContext(InCompileContext);
	BuildFunctionHeadersContext(InSettings, GetFunctionHeaderCompileContext);
	return GetFunctionHeaderCompileContext;
}

FAnimNextGetVariableCompileContext UUAFRigVMAssetEditorData::GetVariableCompileContext(const FRigVMCompileSettings& InSettings, FAnimNextRigVMAssetCompileContext& InCompileContext) const
{
	// Since the compile context is a reference it must be set in advance by the caller. If we created it we would return a ref to a temp.
	ensureMsgf(this == InCompileContext.OwningAssetEditorData, TEXT("Crossing RigVM asset with a different asset's compile context. Expect incorrect memory layout / variable generation"));

	{
		FAnimNextGetFunctionHeaderCompileContext GetFunctionHeaderCompileContext(InCompileContext);
		BuildFunctionHeadersContext(InSettings, GetFunctionHeaderCompileContext);
	}

	BuildFunctionWrapperEventVariables(InCompileContext);

	FAnimNextGetVariableCompileContext GetVariableCompileContext(InCompileContext);
	BuildProgrammaticVariablesContext(InSettings, GetVariableCompileContext);
	return GetVariableCompileContext;
}

UObject* UUAFRigVMAssetEditorData::CreateNewSubEntry(UUAFRigVMAssetEditorData* InEditorData, TSubclassOf<UObject> InClass)
{
	UObject* NewEntry = NewObject<UObject>(InEditorData, InClass.Get(), NAME_None, RF_Transactional);
	// If we are a transient asset, dont use external packages
	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset(InEditorData);
	check(Asset);

	return NewEntry;
}

UUAFRigVMAssetEntry* UUAFRigVMAssetEditorData::FindEntryForRigVMGraph(const URigVMGraph* InRigVMGraph) const
{
	for(UUAFRigVMAssetEntry* Entry : Entries)
	{
		if(IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
		{
			if (const URigVMGraph* RigVMGraph = GraphInterface->GetRigVMGraph())
			{
				if(RigVMGraph == InRigVMGraph)
				{
					return Entry;
				}
			}
		}
	}

	return nullptr;
}

UUAFRigVMAssetEntry* UUAFRigVMAssetEditorData::FindEntryForRigVMEdGraph(const URigVMEdGraph* InRigVMEdGraph) const
{
	for (UUAFRigVMAssetEntry* Entry : Entries)
	{
		if (IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
		{
			if (GraphInterface->GetEdGraph() == InRigVMEdGraph)
			{
				return Entry;
			}
		}
	}

	return nullptr;
}

void UUAFRigVMAssetEditorData::CreateEdGraphForCollapseNode(URigVMCollapseNode* InNode, bool bForce)
{
	check(InNode);
	URigVMGraph* CollapseNodeGraph = InNode->GetGraph();
	check(CollapseNodeGraph);

	if (bForce)
	{
		RemoveEdGraphForCollapseNode(InNode, false);
	}

	// For Function node
	if (InNode->GetGraph()->IsA<URigVMFunctionLibrary>())
	{
		if (URigVMGraph* ContainedGraph = InNode->GetContainedGraph())
		{
			bool bFunctionGraphExists = false;
			for (UEdGraph* FunctionGraph : FunctionEdGraphs)
			{
				if (URigVMEdGraph* RigFunctionGraph = Cast<URigVMEdGraph>(FunctionGraph))
				{
					if (RigFunctionGraph->ModelNodePath == ContainedGraph->GetNodePath())
					{
						bFunctionGraphExists = true;
						break;
					}
				}
			}

			if (!bFunctionGraphExists)
			{
				const FName SubGraphName = RigVMClient.GetUniqueName(this, *InNode->GetName());
				// create a sub graph
				UAnimNextEdGraph* RigFunctionGraph = NewObject<UAnimNextEdGraph>(this, SubGraphName, RF_Transactional);
				RigFunctionGraph->Schema = UAnimNextEdGraphSchema::StaticClass();
				RigFunctionGraph->bAllowRenaming = true;
				RigFunctionGraph->bEditable = true;
				RigFunctionGraph->bAllowDeletion = true;
				RigFunctionGraph->ModelNodePath = ContainedGraph->GetNodePath();
				RigFunctionGraph->bIsFunctionDefinition = true;

				RigFunctionGraph->Initialize(this);

				FunctionEdGraphs.Add(RigFunctionGraph);

				RigVMClient.GetOrCreateController(ContainedGraph)->ResendAllNotifications();
			}
		}
	}
	// --- For Collapse nodes ---
	else if (URigVMEdGraph* RigEdGraph = Cast<URigVMEdGraph>(GetEditorObjectForRigVMGraph(InNode->GetGraph())))
	{
		if (URigVMGraph* ContainedGraph = InNode->GetContainedGraph())
		{
			bool bSubGraphExists = false;

			const FString ContainedGraphNodePath = ContainedGraph->GetNodePath();
			for (UEdGraph* SubGraph : RigEdGraph->SubGraphs)
			{
				if (UAnimNextEdGraph* SubRigGraph = Cast<UAnimNextEdGraph>(SubGraph))
				{
					if (SubRigGraph->ModelNodePath == ContainedGraphNodePath)
					{
						bSubGraphExists = true;
						break;
					}
				}
			}

			if (!bSubGraphExists)
			{
				bool bEditable = true;
				if (InNode->IsA<URigVMAggregateNode>())
				{
					bEditable = false;
				}

				UObject* Outer = FindEntryForRigVMGraph(CollapseNodeGraph->GetRootGraph());
				if (Outer == nullptr)
				{
					Outer = this; // function library graph has no entry
				}

				const FName SubGraphName = RigVMClient.GetUniqueName(Outer, *InNode->GetEditorSubGraphName());
				// create a sub graph, no need to set external package if outer is an Entry
				UAnimNextEdGraph* SubRigGraph = NewObject<UAnimNextEdGraph>(Outer, SubGraphName, RF_Transactional);
				SubRigGraph->Schema = UAnimNextEdGraphSchema::StaticClass();
				SubRigGraph->bAllowRenaming = 1;
				SubRigGraph->bEditable = bEditable;
				SubRigGraph->bAllowDeletion = 1;
				SubRigGraph->ModelNodePath = ContainedGraphNodePath;
				SubRigGraph->bIsFunctionDefinition = false;

				RigEdGraph->SubGraphs.Add(SubRigGraph);

				SubRigGraph->Initialize(this);

				GetOrCreateController(ContainedGraph)->ResendAllNotifications();
			}
		}
	}
}

bool UUAFRigVMAssetEditorData::RemoveEdGraphForCollapseNode(URigVMCollapseNode* InNode, bool bNotify)
{
	check(InNode);

	if (InNode->GetGraph()->IsA<URigVMFunctionLibrary>())
	{
		if (URigVMGraph* ContainedGraph = InNode->GetContainedGraph())
		{
			for (UEdGraph* FunctionGraph : FunctionEdGraphs)
			{
				if (URigVMEdGraph* RigFunctionGraph = Cast<URigVMEdGraph>(FunctionGraph))
				{
					if (RigFunctionGraph->ModelNodePath == ContainedGraph->GetNodePath())
					{
						if (URigVMController* SubController = GetController(ContainedGraph))
						{
							SubController->OnModified().RemoveAll(RigFunctionGraph);
						}

						if (RigVMGraphModifiedEvent.IsBound() && bNotify)
						{
							RigVMGraphModifiedEvent.Broadcast(ERigVMGraphNotifType::NodeRemoved, InNode->GetGraph(), InNode);
						}

						FunctionEdGraphs.Remove(RigFunctionGraph);
						RigFunctionGraph->Rename(nullptr, GetTransientPackage(), REN_AllowPackageLinkerMismatch | REN_DontCreateRedirectors);
						RigFunctionGraph->MarkAsGarbage();
						return bNotify;
					}
				}
			}
		}
	}
	else if (URigVMEdGraph* RigGraph = Cast<URigVMEdGraph>(GetEditorObjectForRigVMGraph(InNode->GetGraph())))
	{
		if (URigVMGraph* ContainedGraph = InNode->GetContainedGraph())
		{
			for (UEdGraph* SubGraph : RigGraph->SubGraphs)
			{
				if (URigVMEdGraph* SubRigGraph = Cast<URigVMEdGraph>(SubGraph))
				{
					if (SubRigGraph->ModelNodePath == ContainedGraph->GetNodePath())
					{
						if (URigVMController* SubController = GetController(ContainedGraph))
						{
							SubController->OnModified().RemoveAll(SubRigGraph);
						}

						if (RigVMGraphModifiedEvent.IsBound() && bNotify)
						{
							RigVMGraphModifiedEvent.Broadcast(ERigVMGraphNotifType::NodeRemoved, InNode->GetGraph(), InNode);
						}

						RigGraph->SubGraphs.Remove(SubRigGraph);
						SubRigGraph->Rename(nullptr, GetTransientPackage(), REN_AllowPackageLinkerMismatch | REN_DontCreateRedirectors);
						SubRigGraph->MarkAsGarbage();
						return bNotify;
					}
				}
			}
		}
	}

	return false;
}

UEdGraph* UUAFRigVMAssetEditorData::CreateEdGraph(URigVMGraph* InRigVMGraph, bool bForce)
{
	check(InRigVMGraph);

	if(InRigVMGraph->IsA<URigVMFunctionLibrary>())
	{
		return nullptr;
	}

	const bool bIsTransient = InRigVMGraph->HasAnyFlags(RF_Transient);
	IUAFRigVMGraphInterface* Entry = Cast<IUAFRigVMGraphInterface>(FindEntryForRigVMGraph(InRigVMGraph));
	if(Entry == nullptr && !bIsTransient)
	{
		// Not found, we could be adding a new entry, in which case the graph wont be assigned yet
		check(Entries.Num() > 0);
		check(Cast<IUAFRigVMGraphInterface>(Entries.Last()) != nullptr);
		check(Cast<IUAFRigVMGraphInterface>(Entries.Last())->GetRigVMGraph() == nullptr);
		Entry = Cast<IUAFRigVMGraphInterface>(FindEntryForRigVMGraph(nullptr));
	}

	if(Entry == nullptr && !bIsTransient)
	{
		return nullptr;
	}
	
	if(bForce)
	{
		RemoveEdGraph(InRigVMGraph);
	}

	UObject* Outer = nullptr;
	EObjectFlags Flags = RF_NoFlags;
	if(!bIsTransient)
	{
		Outer = CastChecked<UObject>(Entry);
		Flags = RF_Transactional;
	}
	else
	{
		// This outer is to allow URigVMEdGraph::GetModel to retrieve the graph in 'preview' scenarios 
		Outer = InRigVMGraph;
		Flags = RF_Transient;
	}

	const FName GraphName = Entry != nullptr ? RigVMClient.GetUniqueName(Outer, Entry->GetGraphName()) : NAME_None;
	UAnimNextEdGraph* RigFunctionGraph = NewObject<UAnimNextEdGraph>(Outer, GraphName, Flags);
	RigFunctionGraph->Schema = UAnimNextEdGraphSchema::StaticClass();
	RigFunctionGraph->bAllowDeletion = true;
	RigFunctionGraph->bIsFunctionDefinition = false;
	RigFunctionGraph->ModelNodePath = InRigVMGraph->GetNodePath();
	RigFunctionGraph->Initialize(this);

	if(!bIsTransient)
	{
		Entry->SetEdGraph(RigFunctionGraph);
		if(Entry->GetRigVMGraph() == nullptr)
		{
			Entry->SetRigVMGraph(InRigVMGraph);
		}
		else
		{
			check(Entry->GetRigVMGraph() == InRigVMGraph);
		}
	}

	return RigFunctionGraph;
}

bool UUAFRigVMAssetEditorData::RemoveEdGraph(URigVMGraph* InModel)
{
	if(IUAFRigVMGraphInterface* Entry = Cast<IUAFRigVMGraphInterface>(FindEntryForRigVMGraph(InModel)))
	{
		RigVMClient.DestroyObject(Entry->GetEdGraph());
		Entry->SetEdGraph(nullptr);
		return true;
	}
	return false;
}

namespace UE::UAF::UncookedOnly::Private
{
	/** The add_variable call that makes a variable of this name, type, default, scope and category. */
	static FString MakeAddVariablePythonCommand(FName InName, const FAnimNextParamType& InType, const FString& InDefaultValue, EUAFVariableScope InScope, const FString& InCategory)
	{
		const FString ValueTypeString = InType.GetValueTypeObject() ?
				FString::Printf(TEXT("unreal.%s.static_%s()"), *InType.GetValueTypeObject()->GetName(), InType.GetValueTypeObject()->IsA<UScriptStruct>() ? TEXT("struct") : TEXT("class"))
				: TEXT("None");
		// the scope is only printed when it isn't the default
		const FString ScopeString = InScope != EUAFVariableScope::Internal ?
				FString::Printf(TEXT(", scope=%s"), *RigVMPythonUtils::EnumValueToPythonString<EUAFVariableScope>(static_cast<int64>(InScope)))
				: FString();
		const FString CategoryString = !InCategory.IsEmpty() ?
				FString::Printf(TEXT(", category='%s'"), *InCategory.ReplaceCharWithEscapedChar())
				: FString();
		return FString::Printf(TEXT("asset.add_variable('%s', %s, %s, %s, '%s'%s%s)"),
								*InName.ToString(),
								*RigVMPythonUtils::EnumValueToPythonString<EPropertyBagPropertyType>(static_cast<int64>(InType.GetValueType())),
								*RigVMPythonUtils::EnumValueToPythonString<EPropertyBagContainerType>(static_cast<int64>(InType.GetContainerType())),
								*ValueTypeString,
								*InDefaultValue,
								*ScopeString,
								*CategoryString);
	}
}

UAnimNextVariableEntry* UUAFRigVMAssetLibrary::AddVariable(UUAFRigVMAsset* InAsset, FName InName, EPropertyBagPropertyType InValueType,
	EPropertyBagContainerType InContainerType, const UObject* InValueTypeObject, const FString& InDefaultValue, bool bSetupUndoRedo, bool bPrintPythonCommand, EUAFVariableScope InScope, const FString& InCategory)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::AddVariable: Invalid asset supplied."));
		return nullptr;
	}
	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);

	// The variable and its category are one undo step
	TOptional<FScopedTransaction> Transaction;
	if (bSetupUndoRedo && !InCategory.IsEmpty())
	{
		Transaction.Emplace(NSLOCTEXT("UAFRigVMAssetLibrary", "AddVariable", "Add Variable"));
	}

	// The editor data's command has no category, so a variable with one prints its own
	const FAnimNextParamType Type(InValueType, InContainerType, InValueTypeObject);
	UAnimNextVariableEntry* Entry = EditorData->AddVariable(InName, Type, InDefaultValue, bSetupUndoRedo, bPrintPythonCommand && InCategory.IsEmpty(), InScope);
	if (Entry != nullptr && !InCategory.IsEmpty())
	{
		static_cast<IUAFRigVMVariableInterface*>(Entry)->SetVariableCategory(InCategory, bSetupUndoRedo);
		if (bPrintPythonCommand)
		{
			RigVMPythonUtils::Print(EditorData->GetName(), UE::UAF::UncookedOnly::Private::MakeAddVariablePythonCommand(InName, Type, InDefaultValue, InScope, InCategory));
		}
	}
	return Entry;
}

UAnimNextVariableEntry* UUAFRigVMAssetEditorData::AddVariable(FName InName, FAnimNextParamType InType, const FString& InDefaultValue, bool bSetupUndoRedo, bool bPrintPythonCommand, EUAFVariableScope InScope)
{
	using namespace UE::UAF::UncookedOnly;

	if(InName == NAME_None)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddVariable: Invalid variable name supplied."));
		return nullptr;
	}

	if(!GetEntryClasses().Contains(UAnimNextVariableEntry::StaticClass()) || !CanAddNewEntry(UAnimNextVariableEntry::StaticClass()))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddVariable: Cannot add a variable to this asset - entry is not allowed."));
		return nullptr;
	}
	
	if (!InType.IsValid())
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::AddVariable: Cannot add a variable to this asset - type (%s) is not valid."), *InType.ToString()));
		return nullptr;
	}
	
	if (InType.ToRigVMTemplateArgument().IsUnknownType() || InType.ToRigVMTemplateArgument().IsWildCard())
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::AddVariable: Cannot add a variable to this asset - type (%s) is not supported by RigVM."), *InType.ToString()));
		return nullptr;
	}

	if (!CanDeclareVariableScope(InScope))
	{
		ReportError(*FString::Printf(TEXT("UUAFRigVMAssetEditorData::AddVariable: Cannot add a variable to this asset - scope (%s) is not allowed on this asset type."), *UEnum::GetValueAsString(InScope)));
		return nullptr;
	}

	// Check for duplicate name
	FName NewParameterName = InName;
	auto DuplicateNamePredicate = [&NewParameterName](const UUAFRigVMAssetEntry* InEntry)
	{
		if (!InEntry)
		{
			return false;
		}

		return InEntry->GetEntryName() == NewParameterName;
	};

	// We are about to perform multiple changes, add a scope now to avoid multiple compile broadcasts per change
	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(LOCTEXT("ModifiedAssetsAddVariable", "Add Variable"), Asset);

	bool bAlreadyExists = Entries.ContainsByPredicate(DuplicateNamePredicate);
	int32 NameNumber = InName.GetNumber() + 1;
	while(bAlreadyExists)
	{
		NewParameterName = FName(InName, NameNumber++);
		bAlreadyExists = Entries.ContainsByPredicate(DuplicateNamePredicate);
	}

	UAnimNextVariableEntry* NewEntry = CreateNewSubEntry<UAnimNextVariableEntry>(this);
	{
		TGuardValue<bool> DisableEditorDataNotifications(bSuspendEditorDataNotifications, true);
		TGuardValue<bool> DisableAutoCompile(bAutoRecompileVM, false);

		NewEntry->SetVariableName(NewParameterName, false);
		NewEntry->SetType(InType, false);
		// Input is opt-in per variable
		NewEntry->SetVariableScope(InScope, false);
		if(InDefaultValue.Len() > 0)
		{
			NewEntry->SetDefaultValueFromString(InDefaultValue, false);
		}

		NewEntry->Initialize(this);
	}

	if(bSetupUndoRedo)
	{
		NewEntry->Modify();
		Modify();
	}

	AddEntryInternal(NewEntry);

	CustomizeNewAssetEntry(NewEntry);

	// the requested scope overrides any default scope the asset type applied in CustomizeNewAssetEntry
	NewEntry->SetVariableScope(InScope, false);

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAdded, NewEntry);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(), UE::UAF::UncookedOnly::Private::MakeAddVariablePythonCommand(InName, InType, InDefaultValue, InScope, FString()));
	}

	return NewEntry;
}

UAnimNextEventGraphEntry* UUAFRigVMAssetLibrary::AddEventGraph(UUAFRigVMAsset* InAsset, FName InName, UScriptStruct* InEventStruct, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::AddEventGraph: Invalid asset supplied."));
		return nullptr;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->AddEventGraph(InName, InEventStruct, bSetupUndoRedo, bPrintPythonCommand);
}

UAnimNextEventGraphEntry* UUAFRigVMAssetEditorData::AddEventGraph(FName InName, UScriptStruct* InEventStruct, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	if(InName == NAME_None)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddEventGraph: Invalid graph name supplied."));
		return nullptr;
	}

	if(InEventStruct == nullptr || !InEventStruct->IsChildOf(FRigVMStruct::StaticStruct()))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddEventGraph: Invalid event struct name supplied."));
		return nullptr;
	}

	if(!GetEntryClasses().Contains(UAnimNextEventGraphEntry::StaticClass()) || !CanAddNewEntry(UAnimNextEventGraphEntry::StaticClass()))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddEventGraph: Cannot add an event graph to this asset - entry is not allowed."));
		return nullptr;
	}

	// Check for duplicate name
	FName NewGraphName = InName;
	auto DuplicateNamePredicate = [&NewGraphName](const UUAFRigVMAssetEntry* InEntry)
	{
		return InEntry->GetEntryName() == NewGraphName;
	};

	bool bAlreadyExists = Entries.ContainsByPredicate(DuplicateNamePredicate);
	int32 NameNumber = InName.GetNumber() + 1;
	while(bAlreadyExists)
	{
		NewGraphName = FName(InName, NameNumber++);
		bAlreadyExists =  Entries.ContainsByPredicate(DuplicateNamePredicate);
	}

	// We are about to perform multiple changes, add a scope now to avoid multiple compile broadcasts per change
	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(LOCTEXT("ModifiedAssetsAddEventGraph", "Add Event Graph"), Asset);

	UAnimNextEventGraphEntry* NewEntry = CreateNewSubEntry<UAnimNextEventGraphEntry>(this);
	NewEntry->GraphName = NewGraphName;
	NewEntry->Initialize(this);

	if(bSetupUndoRedo)
	{
		NewEntry->Modify();
		Modify();
	}

	AddEntryInternal(NewEntry);

	// Add new graph
	{
		TGuardValue<bool> EnablePythonPrint(bSuspendPythonMessagesForRigVMClient, !bPrintPythonCommand);
		TGuardValue<bool> DisableAutoCompile(bAutoRecompileVM, false);
		// Editor data has to be the graph outer, or RigVM unique name generator will not work
		URigVMGraph* NewRigVMGraphModel = RigVMClient.CreateModel(URigVMGraph::StaticClass()->GetFName(), UAnimNextEventGraphSchema::StaticClass(), bSetupUndoRedo, this);
		if (ensure(NewRigVMGraphModel))
		{
			// Then, to avoid the graph losing ref due to external package, set the same package as the Entry
			if (!NewRigVMGraphModel->HasAnyFlags(RF_Transient))
			{
				NewRigVMGraphModel->SetExternalPackage(CastChecked<UObject>(NewEntry)->GetExternalPackage());
			}
			ensure(NewRigVMGraphModel);
			NewEntry->Graph = NewRigVMGraphModel;

			RefreshExternalModels();
			RigVMClient.AddModel(NewRigVMGraphModel, true);
			URigVMController* Controller = RigVMClient.GetController(NewRigVMGraphModel);
			UE::UAF::UncookedOnly::FUtils::SetupEventGraph(Controller, InEventStruct, NewGraphName);
		}
	}

	CustomizeNewAssetEntry(NewEntry);

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAdded, NewEntry);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.add_event_graph('%s', unreal.%s)"),
				*InName.ToString(), *InEventStruct->GetName()));
	}

	return NewEntry;
}

UUAFSharedVariablesEntry* UUAFRigVMAssetLibrary::AddSharedVariables(UUAFRigVMAsset* InAsset, UUAFSharedVariables* InSharedVariables, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::AddSharedVariables: Invalid asset supplied."));
		return nullptr;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->AddSharedVariables(InSharedVariables, bSetupUndoRedo, bPrintPythonCommand);
}

UUAFSharedVariablesEntry* UUAFRigVMAssetEditorData::AddSharedVariables(const UUAFSharedVariables* InSharedVariables, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	if(InSharedVariables == nullptr)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Invalid asset supplied."));
		return nullptr;
	}

	if(!GetEntryClasses().Contains(UUAFSharedVariablesEntry::StaticClass()) || !CanAddNewEntry(UUAFSharedVariablesEntry::StaticClass()))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Cannot add a shared variables to this asset - entry is not allowed."));
		return nullptr;
	}
	
	// Check if interface has any public members or if any of its parent interfaces do
	UUAFSharedVariables_EditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(InSharedVariables);
	if(EditorData == nullptr)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Invalid asset supplied - asset has no editor data."));
		return nullptr;
	}

	// Check for circularity
	if(!FUtils::CanAddSharedVariablesReference(this, InSharedVariables))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Circular reference detected."));
		return nullptr;
	}

	// Check for duplicate entry
	if(FUtils::HasSharedVariablesReference(this, InSharedVariables))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Shared variables already referenced."));
		return nullptr;
	}

	// We are about to perform multiple changes, add a scope now to avoid multiple compile broadcasts per change
	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(LOCTEXT("ModifiedAssetsAddSharedVariables", "Add Shared Variables"), Asset);

	UUAFSharedVariablesEntry* NewEntry = CreateNewSubEntry<UUAFSharedVariablesEntry>(this);
	NewEntry->SetAsset(InSharedVariables);
	NewEntry->Initialize(this);

	if(bSetupUndoRedo)
	{
		NewEntry->Modify();
		Modify();
	}

	AddEntryInternal(NewEntry);

	CustomizeNewAssetEntry(NewEntry);

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAdded, NewEntry);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.add_shared_variables(unreal.find_object(outer=None, name='%s'))"),
				 *InSharedVariables->GetPathName()));
	}

	return NewEntry;
}


UUAFSharedVariablesEntry* UUAFRigVMAssetLibrary::AddSharedVariablesStruct(UUAFRigVMAsset* InAsset, UScriptStruct* InStruct, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::AddSharedVariablesStruct: Invalid asset supplied."));
		return nullptr;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->AddSharedVariablesStruct(InStruct, bSetupUndoRedo, bPrintPythonCommand);
}

UUAFSharedVariablesEntry* UUAFRigVMAssetEditorData::AddSharedVariablesStruct(const UScriptStruct* InStruct, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	if(InStruct == nullptr)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariablesStruct: Invalid struct supplied."));
		return nullptr;
	}

	if(!GetEntryClasses().Contains(UUAFSharedVariablesEntry::StaticClass()) || !CanAddNewEntry(UUAFSharedVariablesEntry::StaticClass()))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariablesStruct: Cannot add a shared variables struct to this asset - entry is not allowed."));
		return nullptr;
	}

	// Check for duplicate entry
	auto DuplicatePredicate = [InStruct](const UUAFRigVMAssetEntry* InEntry)
	{
		if(const UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(InEntry))
		{
			return SharedVariablesEntry->GetStruct() == InStruct;
		}
		return false;
	};

	if(Entries.ContainsByPredicate(DuplicatePredicate))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Shared variables struct already referenced."));
		return nullptr;
	}

	// We are about to perform multiple changes, add a scope now to avoid multiple compile broadcasts per change
	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(LOCTEXT("ModifiedAssetsAddSharedVariablesStruct", "Add Shared Variables Struct"),  Asset);

	UUAFSharedVariablesEntry* NewEntry = CreateNewSubEntry<UUAFSharedVariablesEntry>(this);
	NewEntry->SetStruct(InStruct);
	NewEntry->Initialize(this);

	if(bSetupUndoRedo)
	{
		NewEntry->Modify();
		Modify();
	}

	AddEntryInternal(NewEntry);

	CustomizeNewAssetEntry(NewEntry);

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAdded, NewEntry);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.add_shared_variables_struct(unreal.find_object(outer=None, name='%s'))"),
				 *InStruct->GetPathName()));
	}

	return NewEntry;
}

UUAFSharedVariablesEntry* UUAFRigVMAssetEditorData::AddSharedVariablesRigVMAsset(const IRigVMRuntimeAssetInterface* InRigVMAsset, bool bSetupUndoRedo,
	bool bPrintPythonCommand)
{
		using namespace UE::UAF::UncookedOnly;

	if(InRigVMAsset == nullptr)
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariablesRigVMAsset: Invalid asset supplied."));
		return nullptr;
	}

	if(!GetEntryClasses().Contains(UUAFSharedVariablesEntry::StaticClass()) || !CanAddNewEntry(UUAFSharedVariablesEntry::StaticClass()))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Cannot add a shared variables to this asset - entry is not allowed."));
		return nullptr;
	}

	// Check for duplicate entry
	auto DuplicatePredicate = [InRigVMAsset](const UUAFRigVMAssetEntry* InEntry)
	{
		if(const UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(InEntry))
		{
			return SharedVariablesEntry->GetRigVMAsset() == InRigVMAsset;
		}
		return false;
	};

	if(Entries.ContainsByPredicate(DuplicatePredicate))
	{
		ReportError(TEXT("UUAFRigVMAssetEditorData::AddSharedVariables: Shared variables already referenced."));
		return nullptr;
	}

	// We are about to perform multiple changes, add a scope now to avoid multiple compile broadcasts per change
	UUAFRigVMAsset* Asset = FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilationScope CompileScope(LOCTEXT("ModifiedAssetsAddSharedVariables", "Add Shared Variables"), Asset);

	UUAFSharedVariablesEntry* NewEntry = CreateNewSubEntry<UUAFSharedVariablesEntry>(this);
	NewEntry->SetRigVMAsset(InRigVMAsset);
	NewEntry->Initialize(this);

	if(bSetupUndoRedo)
	{
		NewEntry->Modify();
		Modify();
	}

	AddEntryInternal(NewEntry);

	CustomizeNewAssetEntry(NewEntry);

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAdded, NewEntry);

	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.add_shared_variables(unreal.find_object(outer=None, name='%s'))"),
				 *(Cast<UObject>(InRigVMAsset)->GetPathName())));
	}

	return NewEntry;
}

URigVMLibraryNode* UUAFRigVMAssetLibrary::AddFunction(UUAFRigVMAsset* InAsset, FName InFunctionName, bool bInMutable, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::AddFunction: Invalid asset supplied."));
		return nullptr;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->AddFunction(InFunctionName, bInMutable, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetLibrary::AddCategory(UUAFRigVMAsset* InAsset, const FString& CategoryName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::AddCategory: Invalid asset supplied."));
		return false;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->AddCategory(CategoryName, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetLibrary::RenameCategory(UUAFRigVMAsset* InAsset, const FString& CategoryName, const FString& NewCategoryName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::RenameCategory: Invalid asset supplied."));
		return false;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->RenameCategory(CategoryName, NewCategoryName, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetLibrary::RemoveCategory(UUAFRigVMAsset* InAsset, const FString& CategoryName, bool bSetupUndoRedo,
	bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::RemoveCategory: Invalid asset supplied."));
		return false;
	}
	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->RemoveCategory(CategoryName, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFRigVMAssetLibrary::RenameVariable(UUAFRigVMAsset* InAsset, FName InVariableName, FName InNewName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::RenameVariable: Invalid asset supplied."));
		return false;
	}
	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
	if (UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(EditorData->FindEntry(InVariableName)))
	{
		return UE::UAF::UncookedOnly::FUtils::RenameVariable(VariableEntry, InNewName, bSetupUndoRedo, bPrintPythonCommand);
	}

	UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::RenameVariable: Variable '%s' not found."), *InVariableName.ToString()));
	return false;
}

namespace
{
// Reports an error and returns null when the asset is null, so script callers get a script error instead of the check in FUtils::GetEditorData.
UUAFRigVMAssetEditorData* GetEditorDataForScript(UUAFRigVMAsset* InAsset, const TCHAR* InFunctionName)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::%s: Invalid asset supplied."), InFunctionName));
		return nullptr;
	}

	return UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
}
}

URigVMGraph* UUAFRigVMAssetLibrary::GetDefaultModel(UUAFRigVMAsset* InAsset)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetDefaultModel"));
	return EditorData != nullptr ? EditorData->GetDefaultModel() : nullptr;
}

TArray<URigVMGraph*> UUAFRigVMAssetLibrary::GetAllModels(UUAFRigVMAsset* InAsset)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetAllModels"));
	return EditorData != nullptr ? EditorData->GetAllModels() : TArray<URigVMGraph*>();
}

URigVMFunctionLibrary* UUAFRigVMAssetLibrary::GetLocalFunctionLibrary(UUAFRigVMAsset* InAsset)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetLocalFunctionLibrary"));
	return EditorData != nullptr ? EditorData->GetLocalFunctionLibrary() : nullptr;
}

URigVMFunctionLibrary* UUAFRigVMAssetLibrary::GetOrCreateLocalFunctionLibrary(UUAFRigVMAsset* InAsset, bool bSetupUndoRedo)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetOrCreateLocalFunctionLibrary"));
	return EditorData != nullptr ? EditorData->GetOrCreateLocalFunctionLibrary(bSetupUndoRedo) : nullptr;
}

URigVMController* UUAFRigVMAssetLibrary::GetController(UUAFRigVMAsset* InAsset, const URigVMGraph* InGraph)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetController"));
	return EditorData != nullptr ? EditorData->GetController(InGraph) : nullptr;
}

URigVMController* UUAFRigVMAssetLibrary::GetControllerByName(UUAFRigVMAsset* InAsset, const FString InGraphName)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetControllerByName"));
	return EditorData != nullptr ? EditorData->GetControllerByName(InGraphName) : nullptr;
}

URigVMController* UUAFRigVMAssetLibrary::GetControllerByEntryName(UUAFRigVMAsset* InAsset, const FName InEntryName)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetControllerByEntryName"));
	if (EditorData == nullptr)
	{
		return nullptr;
	}

	const IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(EditorData->FindEntry(InEntryName));
	if (GraphInterface == nullptr)
	{
		return nullptr;
	}

	const URigVMGraph* Graph = GraphInterface->GetRigVMGraph();
	if (Graph == nullptr)
	{
		return nullptr;
	}

	return EditorData->GetController(Graph);
}

URigVMController* UUAFRigVMAssetLibrary::GetOrCreateController(UUAFRigVMAsset* InAsset, URigVMGraph* InGraph)
{
	UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetOrCreateController"));
	if (EditorData == nullptr)
	{
		return nullptr;
	}

	// The RigVM client creates a controller for any graph, so a graph from another asset would be edited through this asset's undo and recompile.
	if (InGraph != nullptr && !InGraph->IsIn(EditorData))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::GetOrCreateController: Graph '%s' does not belong to asset '%s'."), *InGraph->GetPathName(), *InAsset->GetPathName()));
		return nullptr;
	}

	return EditorData->GetOrCreateController(InGraph);
}

void UUAFRigVMAssetLibrary::RecompileVM(UUAFRigVMAsset* InAsset)
{
	if (GetEditorDataForScript(InAsset, TEXT("RecompileVM")) != nullptr)
	{
		UE::UAF::UncookedOnly::Compilation::RequestAssetCompilation(InAsset);
	}
}

EAnimNextRigVMAssetState UUAFRigVMAssetLibrary::GetCompilationState(const UUAFRigVMAsset* InAsset)
{
	if (InAsset == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::GetCompilationState: Invalid asset supplied."));
		return EAnimNextRigVMAssetState::Invalid;
	}

	return InAsset->CompilationState;
}

UUAFRigVMAsset* UUAFRigVMAssetLibrary::CreateAsset(TSubclassOf<UFactory> InFactoryClass, FName InName, const FString& InPackagePath)
{
	if (InFactoryClass == nullptr || InFactoryClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("UUAFRigVMAssetLibrary::CreateAsset: no factory class given."));
		return nullptr;
	}

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), InFactoryClass);
	UClass* AssetClass = Factory->GetSupportedClass();
	if (AssetClass == nullptr || !AssetClass->IsChildOf(UUAFRigVMAsset::StaticClass()))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::CreateAsset: '%s' does not make UAF assets."), *InFactoryClass->GetName()));
		return nullptr;
	}

	FText Reason;
	if (InName.IsNone() || !FName::IsValidXName(InName.ToString(), INVALID_OBJECTNAME_CHARACTERS, &Reason))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::CreateAsset: '%s' cannot name an asset. %s"), *InName.ToString(), *Reason.ToString()));
		return nullptr;
	}

	if (InPackagePath.IsEmpty())
	{
		// Nothing is saved, so a script running twice in a session gets a second asset rather than an error
		const FName AssetName = MakeUniqueObjectName(GetTransientPackage(), AssetClass, InName);
		return Cast<UUAFRigVMAsset>(Factory->FactoryCreateNew(AssetClass, GetTransientPackage(), AssetName, RF_Transient | RF_Transactional, nullptr, GWarn));
	}

	const FString PackageName = FPaths::Combine(InPackagePath, InName.ToString());
	if (!FPackageName::IsValidLongPackageName(PackageName, /*bIncludeReadOnlyRoots*/ false, &Reason))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::CreateAsset: '%s' is not a valid package. %s"), *PackageName, *Reason.ToString()));
		return nullptr;
	}

	if (FindObject<UObject>(nullptr, *FString::Printf(TEXT("%s.%s"), *PackageName, *InName.ToString())) != nullptr || FPackageName::DoesPackageExist(PackageName))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFRigVMAssetLibrary::CreateAsset: '%s' already exists."), *PackageName));
		return nullptr;
	}

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	return Cast<UUAFRigVMAsset>(AssetTools.CreateAsset(InName.ToString(), InPackagePath, AssetClass, Factory));
}

namespace UE::UAF::UncookedOnly::Private
{
	/**
	 * A bindable of InBindableType, or of the type that holds what InBinding reads when that is null, holding InBinding.
	 * Empty, with an error reported, when the binding does not resolve or the bindable type cannot hold its value.
	 * InOwner declares the binding's source, and is the asset it is validated from, so it never counts as another asset.
	 */
	static TInstancedStruct<FBindableValueBase> MakeBoundBindable(const FUAFPropertyBinding& InBinding, const UUAFRigVMAsset& InOwner, UScriptStruct* InBindableType, const FString& InSourceLabel)
	{
		const FAnimNextParamType SourceType = BindingPropertyUtils::Validation::GetBindingValueType(InBinding);
		const UScriptStruct* BindableType = InBindableType;
		if (BindableType == nullptr && SourceType.IsValid())
		{
			BindableType = FBindableValueBase::GetBindableStructForType(SourceType);
		}

		if (BindableType == nullptr || BindableType == FBindableValueBase::StaticStruct() || !BindableType->IsChildOf(FBindableValueBase::StaticStruct()))
		{
			if (InBindableType != nullptr)
			{
				UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("'%s' is not a bindable value type, such as unreal.BindableFloat."), *InBindableType->GetName()));
			}
			else if (!SourceType.IsValid())
			{
				// Validating against no type says why the source does not resolve
				const EBindingValidationResult Result = BindingPropertyUtils::Validation::ValidatePropertyBinding(InBinding, FAnimNextParamType(), &InOwner);
				UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("Cannot bind to %s in '%s': %s"), *InSourceLabel, *InOwner.GetName(),
					*BindingPropertyUtils::Validation::ResultToText(Result).ToString()));
			}
			else
			{
				UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("No bindable value type holds a %s, the type of %s. Pass the bindable type to make."),
					*SourceType.ToString(), *InSourceLabel));
			}
			return TInstancedStruct<FBindableValueBase>();
		}

		TInstancedStruct<FBindableValueBase> Bindable;
		Bindable.InitializeAsScriptStruct(BindableType);
		if (BindableType->IsChildOf(FBindableEnum::StaticStruct()))
		{
			if (UEnum* EnumClass = const_cast<UEnum*>(Cast<UEnum>(SourceType.GetValueTypeObject())))
			{
				static_cast<FBindableEnum&>(Bindable.GetMutable()).SetEnumClass(EnumClass);
			}
		}

		const FAnimNextParamType TargetType = FBindableValueBase::GetBindableValueType(BindableType, Bindable.GetPtr());
		const EBindingValidationResult Result = BindingPropertyUtils::Validation::ValidatePropertyBinding(InBinding, TargetType, &InOwner);
		if (Result != EBindingValidationResult::Valid)
		{
			UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("Cannot bind a %s to %s in '%s': %s"), *BindableType->GetName(), *InSourceLabel, *InOwner.GetName(),
				*BindingPropertyUtils::Validation::ResultToText(Result).ToString()));
			return TInstancedStruct<FBindableValueBase>();
		}

		Bindable.GetMutable().SetBinding(InBinding);
		return Bindable;
	}
}

TInstancedStruct<FBindableValueBase> UUAFRigVMAssetLibrary::MakeVariableBinding(UUAFRigVMAsset* InVariableOwner, FName InVariableName, const FString& InSubPropertyPath, UScriptStruct* InBindableType)
{
	using namespace UE::UAF::UncookedOnly;

	if (GetEditorDataForScript(InVariableOwner, TEXT("MakeVariableBinding")) == nullptr)
	{
		return TInstancedStruct<FBindableValueBase>();
	}

	FUAFPropertyBinding Binding;
	Binding.SourceVariable = FAnimNextVariableReference::FromName(InVariableName, InVariableOwner);
	Binding.SourceType = EUAFBindingSourceType::Variable;
	if (!InSubPropertyPath.IsEmpty())
	{
		Binding.SourceType = EUAFBindingSourceType::SubProperty;

		// FromString reads array indices as well as members, as GetBindingSource writes them with ToString
		if (!Binding.SubPropertyPath.FromString(InSubPropertyPath))
		{
			UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("'%s' is not a valid sub-property path."), *InSubPropertyPath));
			return TInstancedStruct<FBindableValueBase>();
		}
	}

	const FString SourceLabel = InSubPropertyPath.IsEmpty()
		? FString::Printf(TEXT("variable '%s'"), *InVariableName.ToString())
		: FString::Printf(TEXT("variable '%s.%s'"), *InVariableName.ToString(), *InSubPropertyPath);
	return Private::MakeBoundBindable(Binding, *InVariableOwner, InBindableType, SourceLabel);
}

TInstancedStruct<FBindableValueBase> UUAFRigVMAssetLibrary::MakeFunctionBinding(UUAFRigVMAsset* InFunctionOwner, FName InFunctionName, UScriptStruct* InBindableType)
{
	using namespace UE::UAF::UncookedOnly;

	IRigVMGraphFunctionHost* FunctionHost = Cast<IRigVMGraphFunctionHost>(GetEditorDataForScript(InFunctionOwner, TEXT("MakeFunctionBinding")));
	if (FunctionHost == nullptr)
	{
		return TInstancedStruct<FBindableValueBase>();
	}

	FRigVMGraphFunctionStore* FunctionStore = FunctionHost->GetRigVMGraphFunctionStore();
	const FRigVMGraphFunctionData* FunctionData = FunctionStore != nullptr ? FunctionStore->FindFunctionByName(InFunctionName) : nullptr;
	if (FunctionData == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("Cannot find function '%s' in '%s'."), *InFunctionName.ToString(), *InFunctionOwner->GetName()));
		return TInstancedStruct<FBindableValueBase>();
	}

	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Function;
	Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(FunctionData->Header, InFunctionOwner));

	// A function binding needs an argument for each of the function's inputs, which start at the inputs' pin defaults
	BindingPropertyUtils::RegenerateFunctionArguments(Binding.FunctionCall);

	return Private::MakeBoundBindable(Binding, *InFunctionOwner, InBindableType, FString::Printf(TEXT("function '%s'"), *InFunctionName.ToString()));
}

bool UUAFRigVMAssetLibrary::GetBindingSource(const TInstancedStruct<FBindableValueBase>& InBindable, FName& OutSourceName, FString& OutSubPropertyPath, bool& bOutIsFunction, UUAFRigVMAsset*& OutSourceOwner)
{
	using namespace UE::UAF::UncookedOnly;

	OutSourceName = NAME_None;
	OutSubPropertyPath.Reset();
	bOutIsFunction = false;
	OutSourceOwner = nullptr;

	// Python passes any struct for an instanced struct, so the type is checked here
	const UScriptStruct* BindableType = InBindable.GetScriptStruct();
	if (BindableType == nullptr || !BindableType->IsChildOf(FBindableValueBase::StaticStruct()))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("'%s' is not a bindable value, such as unreal.BindableFloat."),
			BindableType != nullptr ? *BindableType->GetName() : TEXT("None")));
		return false;
	}

	const FUAFPropertyBinding* Binding = InBindable.Get().GetBinding();
	if (Binding == nullptr)
	{
		return false;
	}

	if (Binding->SourceType == EUAFBindingSourceType::Function)
	{
		bOutIsFunction = true;
		const FAnimNextFunctionReference& Function = Binding->FunctionCall.GetFunction();
		BindingPropertyUtils::Validation::ValidateFunctionReference(Function, Function.GetObject().Get(), &OutSourceName);
		OutSourceOwner = const_cast<UUAFRigVMAsset*>(Cast<UUAFRigVMAsset>(Function.GetObject().Get()));
		return true;
	}

	OutSourceName = Binding->SourceVariable.GetName();
	OutSourceOwner = const_cast<UUAFRigVMAsset*>(Cast<UUAFRigVMAsset>(Binding->SourceVariable.GetObject().Get()));
	if (Binding->SourceType == EUAFBindingSourceType::SubProperty)
	{
		OutSubPropertyPath = Binding->SubPropertyPath.ToString();
	}
	return true;
}

TArray<FUAFVariableInfo> UUAFRigVMAssetLibrary::GetVariables(UUAFRigVMAsset* InAsset)
{
	TArray<FUAFVariableInfo> Variables;
	const UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetVariables"));
	if (EditorData == nullptr)
	{
		return Variables;
	}

	EditorData->ForEachEntryOfType<IUAFRigVMVariableInterface>([&Variables](const IUAFRigVMVariableInterface* InEntry)
	{
		FUAFVariableInfo& Variable = Variables.AddDefaulted_GetRef();
		Variable.Name = InEntry->GetVariableName();
		const FAnimNextParamType Type = InEntry->GetType();
		Variable.Type = Type.ToString();
		Variable.ValueType = Type.GetValueType();
		Variable.ContainerType = Type.GetContainerType();
		Variable.ValueTypeObject = const_cast<UObject*>(Type.GetValueTypeObject());
		Variable.Scope = InEntry->GetVariableScope();
		InEntry->GetDefaultValueString(Variable.DefaultValue);
		Variable.Category = FString(InEntry->GetVariableCategory());
		return true;
	});
	return Variables;
}

TArray<FUAFFunctionInfo> UUAFRigVMAssetLibrary::GetFunctions(UUAFRigVMAsset* InAsset)
{
	using namespace UE::UAF::UncookedOnly;

	TArray<FUAFFunctionInfo> Functions;
	const UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetFunctions"));
	if (EditorData == nullptr)
	{
		return Functions;
	}

	auto AddFunctions = [&Functions](const TArray<FRigVMGraphFunctionData>& InFunctionData, bool bInPublic)
	{
		for (const FRigVMGraphFunctionData& FunctionData : InFunctionData)
		{
			const FRigVMGraphFunctionHeader& Header = FunctionData.Header;
			if (!Header.IsValid())
			{
				continue;
			}

			FUAFFunctionInfo& Function = Functions.AddDefaulted_GetRef();
			Function.Name = Header.Name;
			Function.bPublic = bInPublic;

			const FAnimNextParamType ReturnType = BindingPropertyUtils::Validation::GetFunctionReturnType(Header);
			Function.ReturnType = ReturnType.IsValid() ? ReturnType.ToString() : FString();

			for (const FRigVMGraphFunctionArgument& Argument : Header.Arguments)
			{
				if (BindingPropertyUtils::IsCallerSuppliedInput(Argument))
				{
					FUAFFunctionInputInfo& Input = Function.Inputs.AddDefaulted_GetRef();
					Input.Name = Argument.Name;
					Input.Type = Argument.CPPType.ToString();
					Input.DefaultValue = Argument.DefaultValue;
				}
			}
		}
	};
	AddFunctions(EditorData->GraphFunctionStore.PublicFunctions, /*bInPublic*/ true);
	AddFunctions(EditorData->GraphFunctionStore.PrivateFunctions, /*bInPublic*/ false);
	return Functions;
}

TArray<FUAFBindingSourceInfo> UUAFRigVMAssetLibrary::GetBindingSources(UUAFRigVMAsset* InAsset, const TInstancedStruct<FBindableValueBase>& InBindable)
{
	using namespace UE::UAF::UncookedOnly;

	TArray<FUAFBindingSourceInfo> Sources;
	const UUAFRigVMAssetEditorData* EditorData = GetEditorDataForScript(InAsset, TEXT("GetBindingSources"));
	if (EditorData == nullptr)
	{
		return Sources;
	}

	// Python passes any struct for an instanced struct, so the type is checked here
	const UScriptStruct* BindableType = InBindable.GetScriptStruct();
	if (BindableType == nullptr || !BindableType->IsChildOf(FBindableValueBase::StaticStruct()))
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("'%s' is not a bindable value, such as unreal.BindableFloat."),
			BindableType != nullptr ? *BindableType->GetName() : TEXT("None")));
		return Sources;
	}

	// From the value rather than its type alone, so an enum or struct bindable asks for its own enum or struct
	const FAnimNextParamType TargetType = FBindableValueBase::GetBindableValueType(BindableType, InBindable.GetPtr());

	// A binding is valid from InAsset as the compiler checks it, or will be once assigning it makes the source public
	auto CanBind = [InAsset, &TargetType](const FUAFPropertyBinding& InBinding)
	{
		const EBindingValidationResult Result = BindingPropertyUtils::Validation::ValidatePropertyBinding(InBinding, TargetType, InAsset);
		return Result == EBindingValidationResult::Valid
			|| Result == EBindingValidationResult::VariableNotVisibleCrossAsset
			|| Result == EBindingValidationResult::MissingSharedVariableDependency
			|| Result == EBindingValidationResult::FunctionNotCallableCrossAsset;
	};

	// The asset itself, then the shared variables assets it uses. A shared variables struct declares no asset to bind to.
	TArray<UUAFRigVMAsset*> Owners = { InAsset };
	for (UUAFRigVMAsset* SharedAsset : EditorData->GetSharedVariablesAssets())
	{
		Owners.AddUnique(SharedAsset);
	}

	for (UUAFRigVMAsset* Owner : Owners)
	{
		const UUAFRigVMAssetEditorData* OwnerData = FUtils::GetEditorData(Owner);
		if (OwnerData == nullptr)
		{
			continue;
		}

		OwnerData->ForEachEntryOfType<IUAFRigVMVariableInterface>([&Sources, &CanBind, Owner](const IUAFRigVMVariableInterface* InEntry)
		{
			FUAFPropertyBinding Binding;
			Binding.SourceType = EUAFBindingSourceType::Variable;
			Binding.SourceVariable = FAnimNextVariableReference::FromName(InEntry->GetVariableName(), Owner);
			if (CanBind(Binding))
			{
				FUAFBindingSourceInfo& Source = Sources.AddDefaulted_GetRef();
				Source.Owner = Owner;
				Source.Name = InEntry->GetVariableName();
				Source.Type = InEntry->GetType().ToString();
			}
			return true;
		});

		for (const TArray<FRigVMGraphFunctionData>* FunctionData : { &OwnerData->GraphFunctionStore.PublicFunctions, &OwnerData->GraphFunctionStore.PrivateFunctions })
		{
			for (const FRigVMGraphFunctionData& Function : *FunctionData)
			{
				if (!Function.Header.IsValid())
				{
					continue;
				}

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Function.Header, Owner));
				BindingPropertyUtils::RegenerateFunctionArguments(Binding.FunctionCall);
				if (CanBind(Binding))
				{
					FUAFBindingSourceInfo& Source = Sources.AddDefaulted_GetRef();
					Source.Owner = Owner;
					Source.Name = Function.Header.Name;
					Source.bIsFunction = true;
					Source.Type = BindingPropertyUtils::Validation::GetFunctionReturnType(Function.Header).ToString();
				}
			}
		}
	}

	return Sources;
}

URigVMLibraryNode* UUAFRigVMAssetEditorData::AddFunction(FName InFunctionName, bool bInMutable, bool bInSetupUndoRedo, bool bPrintPythonCommand)
{
	URigVMController* Controller = RigVMClient.GetOrCreateController(GetLocalFunctionLibrary());
	URigVMLibraryNode* Node = Controller->AddFunctionToLibrary(InFunctionName, bInMutable, FVector2D::ZeroVector, bInSetupUndoRedo, false);
	
	if (bPrintPythonCommand)
	{
		RigVMPythonUtils::Print(GetName(),
				FString::Printf(TEXT("asset.add_function('%s', %s)"),
				 *InFunctionName.ToString(),
				 bInMutable ? TEXT("True") : TEXT("False")));
	}

	return Node;
}

bool UUAFRigVMAssetEditorData::HasPublicVariables() const
{
	for(UUAFRigVMAssetEntry* Entry : Entries)
	{
		if(UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			if(UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope()))
			{
				return true;
			}
		}
		else if(UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			if(SharedVariablesEntry->GetAsset())
			{
				UUAFSharedVariables_EditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(SharedVariablesEntry->GetAsset());
				return EditorData->HasPublicVariables();
			}
		}
	}
	return false;
}

void UUAFRigVMAssetEditorData::GetAllVariables(TArray<FVariableInfo>& OutVariables, EVariableRecursion InRecursion, EVariableAccessFilter InAccess) const
{
	for(UUAFRigVMAssetEntry* Entry : Entries)
	{
		if(UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			if (InAccess == EVariableAccessFilter::All ||
				UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope()))
			{
				const UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);

				const FProperty* Property;
				TConstArrayView<uint8> Value;
				VariableEntry->GetDefaultValue(Property, Value);
				
				OutVariables.Add(
					{
						VariableEntry->GetExportName(),
						VariableEntry->GetType(),
						Asset,
						VariableEntry->GetVariableScope(),
						Property,
						Value,
						VariableEntry->GetGuid()
					});
			}
		}
		else if(UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			if (InRecursion == EVariableRecursion::SelfOnly)
			{
				continue;
			}

			switch (SharedVariablesEntry->GetType())
			{
			case EAnimNextSharedVariablesType::Asset:
				if(SharedVariablesEntry->GetAsset())
				{
					UUAFSharedVariables_EditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(SharedVariablesEntry->GetAsset());
					EditorData->GetAllVariables(OutVariables, InRecursion, EVariableAccessFilter::PublicOnly);
				}
				break;
			case EAnimNextSharedVariablesType::Struct:
				if(SharedVariablesEntry->GetStruct())
				{
					TSharedRef<UE::UAF::FStructDataCache> StructData = UE::UAF::FStructDataCache::GetStructInfo(SharedVariablesEntry->GetStruct());
					for (TFieldIterator<FProperty> It(SharedVariablesEntry->GetStruct()); It; ++It)
					{
						const FProperty* Property = *It;
						if (InAccess == EVariableAccessFilter::All || Property->HasAnyPropertyFlags(CPF_NativeAccessSpecifierPublic))
						{
							OutVariables.Add(
								{
									Property->GetFName(),
									FAnimNextParamType::FromProperty(Property),
									SharedVariablesEntry->GetStruct(),
									StructData->GetVariableScope(Property->GetFName()),
									Property,
									TConstArrayView<uint8>(),
									UE::UAF::UncookedOnly::FUtils::GenerateScriptStructPropertyGUID(Property)
								});
						}
					}
				}
				break;
			case EAnimNextSharedVariablesType::RigVMAsset:
				{
					if(const IRigVMRuntimeAssetInterface* RigVMAsset = SharedVariablesEntry->GetRigVMAsset().GetInterface())
					{
						TArray<FRigVMExternalVariable> RigVMVariables = const_cast<IRigVMRuntimeAssetInterface*>(RigVMAsset)->GetExternalVariables();
						for (const FRigVMExternalVariable& Variable : RigVMVariables)
						{
							const FProperty* Property = Variable.GetProperty();
							if (InAccess == EVariableAccessFilter::All || Property->HasAnyPropertyFlags(CPF_NativeAccessSpecifierPublic))
							{
								FGuid Guid = FGuid::NewDeterministicGuid(Property->GetPathName());
								OutVariables.Add(
									{
										Property->GetFName(),
										FAnimNextParamType::FromProperty(Property),
										SharedVariablesEntry->GetRigVMAsset().GetObject(),
										EUAFVariableScope::Internal,
										Property,
										TConstArrayView<uint8>(),
										Guid
									});
							}
						}
					}
				}
				break;
			default:
				checkNoEntry();
			}
		}
	}
}

// Input variable storage is written from outside UAF; a graph Set node would corrupt it.
// Reports each Set on an Input variable as a compile error.
void UUAFRigVMAssetEditorData::ValidateInputVariableWrites(TConstArrayView<URigVMGraph*> InProgrammaticGraphs) const
{
	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);
	if (Asset == nullptr)
	{
		return;
	}

	// Programmatic graphs are not in the client model set; scan them too. Not covered: Set
	// nodes inside another asset's function graphs - model iteration does not descend into them.
	TArray<URigVMGraph*> GraphsToScan = GetRigVMClient()->GetAllModels(true, true);
	for (URigVMGraph* ProgrammaticGraph : InProgrammaticGraphs)
	{
		if (ProgrammaticGraph != nullptr)
		{
			GraphsToScan.Add(ProgrammaticGraph);
			GraphsToScan.Append(ProgrammaticGraph->GetContainedGraphs(true));
		}
	}

	for (URigVMGraph* Graph : GraphsToScan)
	{
		if (Graph == nullptr)
		{
			continue;
		}

		// Variable-binding graphs hold the one allowed Input write: the binding applies the
		// gameplay value. Skip them.
		const TArray<FName> EventNames = Graph->GetEventNames();
		if (EventNames.Contains(FRigUnit_AnimNextExecuteBindings_GT::EventName)
			|| EventNames.Contains(FRigUnit_AnimNextExecuteBindings_WT::EventName))
		{
			continue;
		}

		for (URigVMNode* Node : Graph->GetNodes())
		{
			const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node);
			if (VariableNode == nullptr || VariableNode->IsGetter())
			{
				continue;
			}

			const FName VariableName = VariableNode->GetVariableName();

			// A lambda's closure class is not the friend; VariableScopes lookups must stay in
			// this member body.
			const EUAFVariableScope* Scope = Asset->VariableScopes.Find(VariableName);
			if (Scope == nullptr)
			{
				for (const UUAFRigVMAsset* ReferencedAsset : Asset->GetReferencedVariableAssets())
				{
					if (ReferencedAsset != nullptr)
					{
						Scope = ReferencedAsset->VariableScopes.Find(VariableName);
						if (Scope != nullptr)
						{
							break;
						}
					}
				}
			}

			bool bIsNativeInput = false;
			if (Scope == nullptr)
			{
				for (const UScriptStruct* ReferencedStruct : Asset->GetReferencedVariableStructs())
				{
					if (ReferencedStruct != nullptr && UE::UAF::FStructDataCache::GetStructInfo(ReferencedStruct)->GetVariableScope(VariableName) == EUAFVariableScope::Input)
					{
						bIsNativeInput = true;
						break;
					}
				}
			}

			if (bIsNativeInput || (Scope != nullptr && *Scope == EUAFVariableScope::Input))
			{
				// HandleReportFromCompiler sets bErrorsDuringCompilation and drives CompilationState.
				// A direct Log.Error shows the error but leaves the compile button green.
				HandleReportFromCompiler(
					EMessageSeverity::Error,
					const_cast<URigVMVariableNode*>(VariableNode),
					FString::Printf(TEXT("Variable Node @@ writes to '%s', which has Input scope. Input variables are set from outside UAF (e.g. gameplay) and are read-only inside UAF; only Get nodes are allowed. Remove this node, or change the variable's scope to Internal or Local."), *VariableName.ToString()));
			}
		}
	}
}

void UUAFRigVMAssetEditorData::HandleReportFromCompiler(EMessageSeverity::Type InSeverity, UObject* InSubject, const FString& InMessage) const
{
	if (bSuspendCompilerReports)
	{
		return;
	}

	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilerResultsLog& Log = UE::UAF::UncookedOnly::FCompilationScope::GetLogForObject(Asset);

	// Resolve the subject to its editor-graph counterpart; a pin resolves to itself so the token can focus its details row.
	UObject* SubjectForMessage = InSubject;
	UEdGraphPin* PinForMessage = nullptr;
	URigVMPin* ModelPin = Cast<URigVMPin>(InSubject);
	URigVMNode* ModelNode = ModelPin ? ModelPin->GetNode() : Cast<URigVMNode>(InSubject);

	if(ModelNode)
	{
		UObject* SourceObject = Log.FindSourceObject(ModelNode);
		if(URigVMNode* OriginalModelNode = Cast<URigVMNode>(SourceObject))
		{
			URigVMEdGraphNode* EdGraphNode = UE::UAF::UncookedOnly::FUtils::FindEdNodeForModelNode(OriginalModelNode);
			if (EdGraphNode)
			{
			    SubjectForMessage = EdGraphNode;
			    if(ModelPin)
			    {
				    PinForMessage = EdGraphNode->FindGraphPinFromModelPin(ModelPin, true);
				    if(PinForMessage == nullptr)
				    {
					    PinForMessage = EdGraphNode->FindGraphPinFromModelPin(ModelPin, false);
				    }
			    }
			}
		}
	}

	TSharedPtr<FTokenizedMessage> Message;
	if (InSeverity == EMessageSeverity::Error)
	{
		// see UnitTest "ControlRig.Basics.OrphanedPins" to learn why errors are suppressed this way
		if (VMCompileSettings.SurpressErrors)
		{
			Log.bSilentMode = true;
		}

		if(InMessage.Contains(TEXT("@@")))
		{
			Message = PinForMessage ? Log.Error(*InMessage, PinForMessage) : Log.Error(*InMessage, SubjectForMessage);
		}
		else
		{
			Message = Log.Error(*InMessage);
		}

	}
	else if (InSeverity == EMessageSeverity::Warning)
	{
		if(InMessage.Contains(TEXT("@@")))
		{
			Message = PinForMessage ? Log.Warning(*InMessage, PinForMessage) : Log.Warning(*InMessage, SubjectForMessage);
		}
		else
		{
			Message = Log.Warning(*InMessage);
		}
	}
	else
	{
		if(InMessage.Contains(TEXT("@@")))
		{
			Message = PinForMessage ? Log.Note(*InMessage, PinForMessage) : Log.Note(*InMessage, SubjectForMessage);
		}
		else
		{
			Message = Log.Note(*InMessage);
		}
	}

	if (Message.IsValid())
	{
		HandleMessageFromCompiler(Message.ToSharedRef(), false);
	}
}

void UUAFRigVMAssetEditorData::HandleMessageFromCompiler(TSharedRef<FTokenizedMessage> InMessage, bool bAddMessageToLog) const
{
	if (bSuspendCompilerReports)
	{
		return;
	}

	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);
	FCompilerResultsLog& Log = UE::UAF::UncookedOnly::FCompilationScope::GetLogForObject(Asset);
	
	TSharedPtr<FTokenizedMessage> Message;
	if (InMessage->GetSeverity() == EMessageSeverity::Error)
	{
		// see UnitTest "ControlRig.Basics.OrphanedPins" to learn why errors are suppressed this way
		if (VMCompileSettings.SurpressErrors)
		{
			Log.bSilentMode = true;
		}
		
		// see UnitTest "ControlRig.Basics.OrphanedPins" to learn why errors are suppressed this way
		if (!VMCompileSettings.SurpressErrors)
		{ 
			FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, *InMessage->ToText().ToString(), *FString());
		}

		bErrorsDuringCompilation = true;
	}
	else if (InMessage->GetSeverity() == EMessageSeverity::Warning)
	{
		FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Warning, *InMessage->ToText().ToString(), *FString());

		bWarningsDuringCompilation = true;
	}
	else
	{
		UE_LOGF(LogAnimation, Display, "%ls", *InMessage->ToText().ToString());
	}

	if (bAddMessageToLog)
	{		
		Log.AddTokenizedMessage(InMessage);
	}
}

TConstArrayView<EUAFVariableScope> UUAFRigVMAssetEditorData::GetAllowedVariableScopes() const
{
	static const EUAFVariableScope DefaultScopes[] = { EUAFVariableScope::Internal, EUAFVariableScope::Local };
	return DefaultScopes;
}

bool UUAFRigVMAssetEditorData::CanDeclareVariableScope(EUAFVariableScope InScope) const
{
	return GetAllowedVariableScopes().Contains(InScope);
}

EUAFVariableScope UUAFRigVMAssetEditorData::GetClosestDeclarableVariableScope(EUAFVariableScope InScope) const
{
	if (CanDeclareVariableScope(InScope))
	{
		return InScope;
	}

	// Parameter is Internal with a node-side binding, and sits outside the access ordering below.
	if (InScope == EUAFVariableScope::Parameter)
	{
		return CanDeclareVariableScope(EUAFVariableScope::Internal) ? EUAFVariableScope::Internal : EUAFVariableScope::Local;
	}

	// Enum values order from widest access (Input) to narrowest (Local).
	EUAFVariableScope ClosestScope = EUAFVariableScope::Local;
	for (const EUAFVariableScope AllowedScope : GetAllowedVariableScopes())
	{
		if (AllowedScope > InScope && AllowedScope < ClosestScope)
		{
			ClosestScope = AllowedScope;
		}
	}
	return ClosestScope;
}

void UUAFRigVMAssetEditorData::ClearErrorInfoForAllEdGraphs()
{
	for (UEdGraph* Graph : GetAllEdGraphs())
	{
		URigVMEdGraph* RigGraph = Cast<URigVMEdGraph>(Graph);
		if (RigGraph == nullptr)
		{
			continue;
		}

		for (UEdGraphNode* GraphNode : Graph->Nodes)
		{
			if (URigVMEdGraphNode* RigVMEdGraphNode = Cast<URigVMEdGraphNode>(GraphNode))
			{
				RigVMEdGraphNode->ClearErrorInfo();
			}
		}
	}
}

void UUAFRigVMAssetEditorData::RefreshExternalModels()
{
	GraphModels.Reset();

	for (UUAFRigVMAssetEntry* Entry : Entries)
	{
		if (IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry))
		{
			if(URigVMGraph* Model = GraphInterface->GetRigVMGraph())
			{
				GraphModels.Add(Model);
			}
		}
	}
}


void UUAFRigVMAssetEditorData::RefreshFunctionImplementationGraphs()
{
	FRigVMClient* VMClient = GetRigVMClient();
	TArray<URigVMGraph*> AllModels = VMClient->GetAllModels(false, false);

	for (URigVMGraph* Model : AllModels)
	{
		URigVMController* Controller = RigVMClient.GetOrCreateController(Model);
		if (!Controller)
		{
			continue;
		}

		const bool bSetupUndoRedo = false;

		// Capture current nodes in separate array as binding can change node count.
		// No new function nodes should be introduced, so this is safe
		TArray<URigVMNode*> Nodes = Model->GetNodes();
		for (URigVMNode* Node : Nodes)
		{
			if (URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node))
			{
				// Remove outdated pins & related var nodes
				{
					// Pins will change as we unbind, cache.
					TArray<URigVMPin*> OrphanPins = ReferenceNode->GetOrphanedPins();
					TArray<URigVMNode*> OrphanVars;
					OrphanVars.Reserve(OrphanPins.Num());

					for (URigVMPin* OrphanPin : OrphanPins)
					{
						if (!OrphanPin->IsDefinedAsInputVariable())
						{
							continue;
						}
						OrphanVars.Add(OrphanPin->GetBoundVariableNode());
						Controller->UnbindPinFromVariable(OrphanPin->GetPinPath(), bSetupUndoRedo);
					}
					Controller->RemoveNodes(OrphanVars, bSetupUndoRedo);
					Controller->RemoveUnusedOrphanedPins(ReferenceNode);
				}

				// Bind new pins to variable nodes
				{
					for (URigVMPin* Pin : ReferenceNode->GetPins())
					{
						if (!Pin->IsDefinedAsInputVariable())
						{
							continue;
						}
						Controller->BindPinToVariable(Pin->GetPinPath(), Pin->GetName(), bSetupUndoRedo);
					}
				}
			}
		}
	}
}

void UUAFRigVMAssetEditorData::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);

	UUAFRigVMAssetEditorData* This = CastChecked<UUAFRigVMAssetEditorData>(InThis);

	if (This->CachedExports.IsSet())
	{
		// Cached exports may hold references to objects, so make GC aware
		Collector.AddPropertyReferences(FAnimNextAssetRegistryExports::StaticStruct(), &This->CachedExports.GetValue(), InThis);
	}
}

void UUAFRigVMAssetEditorData::AddEntryInternal(UUAFRigVMAssetEntry* InEntry)
{
	InsertEntryInternal(InEntry, Entries.Num());	
}

void UUAFRigVMAssetEditorData::InsertEntryInternal(UUAFRigVMAssetEntry* InEntry, int32 InsertionIndex)
{
	Entries.Insert(InEntry, InsertionIndex);
}

void UUAFRigVMAssetEditorData::RemoveEntryInternal(UUAFRigVMAssetEntry* InEntry)
{
	Entries.Remove(InEntry);
}

FInstancedPropertyBag UUAFRigVMAssetEditorData::GenerateCombinedPropertyBag(const FRigVMCompileSettings& InSettings, const FAnimNextGetVariableCompileContext& InCompileContext) const
{
	// TODO:
	// It would be nice to remove the requirement that variable names must be unique across all referenced/owned variables inside an asset.
	// This stems from:
	//   1. RigVM external variables needing to have unique names.
	//   2. State tree needing to combine properties into a single property bag and property bag enforcing unique property names.
	// A solution where variable names are qualified using their owned asset as a prefix should be investigated to remove friction when authoring assets with variable dependencies.

	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);

	TArray<FPropertyBagPropertyDesc> PropertyDescriptions;
	TArray<TConstArrayView<uint8>> PropertyDefaultValues;
	// Required to keep default values from being freed
	TArray<FInstancedPropertyBag> GeneratedPropertyBags;
	TMap<FName, TWeakObjectPtr<const UObject>> PropertySourceByName;

	// Flag set in case any properties to be combined overlap, if true will prevent combined property bag from being populated
	bool bHasOverlappingProperties = false;

	// Checks whether or not the provided property name has already been added to PropertyDescriptions, in which case there is an overlap that cannot be resolved
	auto HasOverlappingPropertyName = [this, &PropertyDescriptions, &bHasOverlappingProperties, &PropertySourceByName, Asset](const FName& PropertyNameToAdd, const UObject* SourceObject) -> bool
	{
		const bool bPropertyWithSameNameAlreadyExists = PropertyDescriptions.ContainsByPredicate([&PropertyNameToAdd](const FPropertyBagPropertyDesc& ExistingDesc)
		{
			return ExistingDesc.Name == PropertyNameToAdd;
		});

		if (bPropertyWithSameNameAlreadyExists)
		{
			bHasOverlappingProperties = true;

			// Both conflicting variables get a link, so either can be navigated to; per-source GUIDs tell the two apart.
			UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule& UncookedModule = UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get();
			const TWeakObjectPtr<const UObject>* ExistingSourcePtr = PropertySourceByName.Find(PropertyNameToAdd);
			const UObject* ExistingSource = ExistingSourcePtr ? ExistingSourcePtr->Get() : nullptr;
			const FGuid ExistingEntryGuid = ExistingSource ? UncookedModule.GetVariableGuidByName(PropertyNameToAdd, ExistingSource) : FGuid();
			const FGuid NewEntryGuid = UncookedModule.GetVariableGuidByName(PropertyNameToAdd, SourceObject);

			auto MakeNavToken = [Asset](FName InName, const FGuid& InGuid, const FText& InLabel) -> TSharedRef<IMessageToken>
			{
				FUAFVariableNavigationRequest Request;
				Request.EntryGuid = InGuid;
				Request.VariableName = InName;
				Request.NavigationObject = Asset;
				return FUAFNavigationToken::Create(Asset, TInstancedStruct<FUAFVariableNavigationRequest>::Make(Request), InLabel);
			};

			const TSharedRef<FTokenizedMessage> Message = FTokenizedMessage::Create(EMessageSeverity::Error);
			Message->AddToken(FTextToken::Create(FText::Format(LOCTEXT("DuplicateVariableEntriesPrefix", "Variable '{0}' has an overlapping name, defined in both "), FText::FromName(PropertyNameToAdd))));
			Message->AddToken(MakeNavToken(PropertyNameToAdd, ExistingEntryGuid, FText::FromString(GetNameSafe(ExistingSource))));
			Message->AddToken(FTextToken::Create(LOCTEXT("DuplicateVariableEntriesConjunction", " and ")));
			Message->AddToken(MakeNavToken(PropertyNameToAdd, NewEntryGuid, FText::FromString(GetNameSafe(SourceObject))));
			HandleMessageFromCompiler(Message, true);
		}

		return bPropertyWithSameNameAlreadyExists;
	};

	auto AddInstancedPropertyBag = [this, &PropertyDescriptions, &PropertyDefaultValues, &PropertySourceByName, &InCompileContext, Asset, &HasOverlappingPropertyName](const FInstancedPropertyBag& InPropertyBag, const UObject* SourceAsset, bool bValidateProperties = false)
	{
		if(const UPropertyBag* PropertyBag = InPropertyBag.GetPropertyBagStruct())
		{
			TConstArrayView<FPropertyBagPropertyDesc> VariableDescs = PropertyBag->GetPropertyDescs();
			if(VariableDescs.Num() != 0)
			{
				TArray<TConstArrayView<uint8>> Values;
				
				for (const FPropertyBagPropertyDesc& Desc : VariableDescs)
				{
					if (!bValidateProperties || !HasOverlappingPropertyName(Desc.Name, SourceAsset))
					{
						PropertyDescriptions.Add(Desc);
						PropertyDefaultValues.Add(TConstArrayView<uint8>(InPropertyBag.GetValue().GetMemory() + Desc.CachedProperty->GetOffset_ForInternal(), Desc.CachedProperty->GetSize()));
						PropertySourceByName.Add(Desc.Name, SourceAsset);
					}
				}
			}
		}
	};

	// Input variables live outside this bag but share the RigVM external namespace, so their names are checked once every Internal/Local source is in
	TArray<TPair<FName, const UObject*>> InputNamesToCheck;
	auto GatherInputNames = [&InputNamesToCheck](const FInstancedPropertyBag& InInputBag, const UObject* InSource)
	{
		if (const UPropertyBag* InputBag = InInputBag.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& InputDesc : InputBag->GetPropertyDescs())
			{
				InputNamesToCheck.Emplace(InputDesc.Name, InSource);
			}
		}
	};

	// First add internal variables
	const UE::UAF::UncookedOnly::FVariableBagBuilder AssetBagBuilder(this, InCompileContext);
	FInstancedPropertyBag& AssetBag = GeneratedPropertyBags.Add_GetRef(AssetBagBuilder.BuildVariableDefaults());
	AddInstancedPropertyBag(AssetBag, Asset, false);
	GatherInputNames(AssetBagBuilder.BuildInputVariableDefaults(), Asset);

	// Required to keep default struct property values from being freed
	TArray<FInstancedStruct> InstancedReferenceStructs;
	
	auto AddVariablesVisitor = [&](const UObject* InReferencedVariableSource)
	{
		if (InReferencedVariableSource == nullptr)
		{
			return true;
		}
		
		// Next add shared variables
		if (const UUAFRigVMAsset* ReferencedVariableAsset = Cast<UUAFRigVMAsset>(InReferencedVariableSource))
		{
			const UUAFRigVMAssetEditorData* ReferencedEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(ReferencedVariableAsset);

			FAnimNextRigVMAssetCompileContext CompileContext = { ReferencedEditorData };
			// The builder holds views into the compile context's variables. Keep the
			// context alive as a local, not a temporary.
			const FAnimNextGetVariableCompileContext VariableCompileContext = ReferencedEditorData->GetVariableCompileContext(InSettings, CompileContext);
			const UE::UAF::UncookedOnly::FVariableBagBuilder ReferencedBagBuilder(ReferencedEditorData, VariableCompileContext);
			FInstancedPropertyBag& ReferencedVariableAssetBag = GeneratedPropertyBags.Add_GetRef(ReferencedBagBuilder.BuildVariableDefaults());
			AddInstancedPropertyBag(ReferencedVariableAssetBag, ReferencedVariableAsset, true);
			GatherInputNames(ReferencedBagBuilder.BuildInputVariableDefaults(), ReferencedVariableAsset);
		}
		else if (const UScriptStruct* ReferencedStruct = Cast<UScriptStruct>(InReferencedVariableSource))
		{
			// Allocate default values for populating property bag entries with
			FInstancedStruct& StructInstance = InstancedReferenceStructs.AddDefaulted_GetRef();
			StructInstance.InitializeAs(ReferencedStruct);

			TSharedRef<UE::UAF::FStructDataCache> StructData = UE::UAF::FStructDataCache::GetStructInfo(ReferencedStruct);
			GatherInputNames(StructData->GetNativeInputVariableDefaults(), ReferencedStruct);
			for (const UE::UAF::FStructDataCache::FPropertyInfo& PropertyInfo : StructData->GetProperties())
			{
				const FAnimNextParamType ParamType =  FAnimNextParamType::FromProperty(PropertyInfo.Property);
				const FRigVMTemplateArgumentType RigVMArgumentType = ParamType.ToRigVMTemplateArgument();
				if (!RigVMArgumentType.IsValid() || RigVMArgumentType.IsUnknownType())
				{
					InCompileContext.GetAssetCompileContext().VariableError(PropertyInfo.Property->GetFName(), LOCTEXT("InvalidNativeVariableType", "from '{0}' has unsupported variable type '{1}'"), FText::FromName(ReferencedStruct->GetFName()), FText::FromString(ParamType.ToString()));
					continue;
				}

				if (!HasOverlappingPropertyName(PropertyInfo.Property->GetFName(), ReferencedStruct))
				{
					PropertyDescriptions.Add(FPropertyBagPropertyDesc(PropertyInfo.Property->GetFName(), PropertyInfo.Property));
					PropertyDefaultValues.Add(TConstArrayView<uint8>(StructInstance.GetMemory() + PropertyInfo.Property->GetOffset_ForInternal(), PropertyInfo.Property->GetSize()));
					PropertySourceByName.Add(PropertyInfo.Property->GetFName(), ReferencedStruct);
				}
			}
		}
		else if (const IRigVMRuntimeAssetInterface* ReferencedRigVMAsset = Cast<IRigVMRuntimeAssetInterface>(InReferencedVariableSource))
		{
			TArray<FRigVMExternalVariable> ExternalVariables = const_cast<IRigVMRuntimeAssetInterface*>(ReferencedRigVMAsset)->GetExternalVariables();
			for (FRigVMExternalVariable& ExternalVariable : ExternalVariables)
			{
				FPropertyBagPropertyDesc PropertyDesc(ExternalVariable.GetName(), ExternalVariable.GetProperty());

				if (!HasOverlappingPropertyName(ExternalVariable.GetName(), InReferencedVariableSource))
				{
					PropertyDescriptions.Add(PropertyDesc);
					TConstArrayView<uint8> DefaultValueMemory(ExternalVariable.GetMemory(), ExternalVariable.GetProperty()->GetSize());
					PropertyDefaultValues.Add(DefaultValueMemory);
					PropertySourceByName.Add(ExternalVariable.GetName(), InReferencedVariableSource);
				}
			}
		}

		// Always continue
		return true;
	};


	// Always use vistor for correct ordering when populating variables
	Asset->VisitReferencedVariableSources(AddVariablesVisitor);

	// Any Input sharing a name with an Internal/Local variable fails, whichever asset or struct declares either
	for (const TPair<FName, const UObject*>& InputName : InputNamesToCheck)
	{
		HasOverlappingPropertyName(InputName.Key, InputName.Value);
	}

	// Duplicates were skipped above, so the descs are unique. Populate the bag even after
	// errors; an empty bag blanks every node and editor lookup.
	FInstancedPropertyBag CombinedPropertyBag;
	const EPropertyBagResult Result = CombinedPropertyBag.ReplaceAllPropertiesAndValues(PropertyDescriptions, PropertyDefaultValues);
	if (Result != EPropertyBagResult::Success)
	{
		InCompileContext.GetAssetCompileContext().Error(
			Asset,
			LOCTEXT("FailedToGenerateCombinedPropertyBag", "Failed to generate combined property bag for {0}"), FText::FromName(Asset->GetFName())
		);
	}

	return CombinedPropertyBag;
}

FInstancedPropertyBag UUAFRigVMAssetEditorData::GenerateReferencedInputPropertyBag(const FRigVMCompileSettings& InSettings, const FAnimNextGetVariableCompileContext& InCompileContext) const
{
	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);

	TArray<FPropertyBagPropertyDesc> PropertyDescriptions;
	TArray<TConstArrayView<uint8>> PropertyDefaultValues;
	// Required to keep default values from being freed
	TArray<FInstancedPropertyBag> GeneratedPropertyBags;

	// RigVM external variable names must be unique; the first provider to declare a name wins,
	// matching the runtime resolution order. Overlaps report a compile error.
	auto AddInputPropertyBag = [Asset, &InCompileContext, &PropertyDescriptions, &PropertyDefaultValues](const FInstancedPropertyBag& InPropertyBag, const UObject* InProvider)
	{
		const UPropertyBag* PropertyBag = InPropertyBag.GetPropertyBagStruct();
		if (PropertyBag == nullptr)
		{
			return;
		}

		for (const FPropertyBagPropertyDesc& Desc : PropertyBag->GetPropertyDescs())
		{
			const bool bOverlapsOwnInput = Asset->GetInputVariableDefaults().FindPropertyDescByName(Desc.Name) != nullptr
				|| Asset->GetOutputVariableDefaults().FindPropertyDescByName(Desc.Name) != nullptr;
			const bool bOverlapsEarlierProvider = PropertyDescriptions.ContainsByPredicate([&Desc](const FPropertyBagPropertyDesc& ExistingDesc)
			{
				return ExistingDesc.Name == Desc.Name;
			});
			if (bOverlapsOwnInput || bOverlapsEarlierProvider)
			{
				InCompileContext.GetAssetCompileContext().Error(Asset, LOCTEXT("DuplicateInputVariableEntries", "Input variable(s) with overlapping Name {0} found in {1}"), FText::FromName(Desc.Name), FText::FromString(InProvider->GetPathName()));
				continue;
			}

			PropertyDescriptions.Add(Desc);
			PropertyDefaultValues.Add(TConstArrayView<uint8>(InPropertyBag.GetValue().GetMemory() + Desc.CachedProperty->GetOffset_ForInternal(), Desc.CachedProperty->GetSize()));
		}
	};

	for (const UUAFRigVMAsset* ReferencedAsset : Asset->GetReferencedVariableAssets())
	{
		if (ReferencedAsset == nullptr)
		{
			continue;
		}

		// The compiled Input bag can lag live declarations, so build from live editor data.
		// The builder holds views into the context - keep it alive as a local.
		const UUAFRigVMAssetEditorData* ReferencedEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(ReferencedAsset);
		FAnimNextRigVMAssetCompileContext CompileContext = { ReferencedEditorData };
		const FAnimNextGetVariableCompileContext VariableCompileContext = ReferencedEditorData->GetVariableCompileContext(InSettings, CompileContext);
		const FInstancedPropertyBag& ReferencedInputBag = GeneratedPropertyBags.Add_GetRef(UE::UAF::UncookedOnly::FVariableBagBuilder(ReferencedEditorData, VariableCompileContext).BuildInputVariableDefaults());
		AddInputPropertyBag(ReferencedInputBag, ReferencedAsset);
	}

	// Native structs follow the assets, matching the runtime provider order
	for (const UScriptStruct* ReferencedStruct : Asset->GetReferencedVariableStructs())
	{
		if (ReferencedStruct == nullptr)
		{
			continue;
		}

		TSharedRef<UE::UAF::FStructDataCache> StructData = UE::UAF::FStructDataCache::GetStructInfo(ReferencedStruct);
		const FInstancedPropertyBag& NativeInputDefaults = StructData->GetNativeInputVariableDefaults();
		if (StructData->IsInputStruct())
		{
			for (TFieldIterator<FProperty> It(ReferencedStruct); It; ++It)
			{
				if (NativeInputDefaults.FindPropertyDescByName(It->GetFName()) == nullptr)
				{
					InCompileContext.GetAssetCompileContext().Error(Asset, LOCTEXT("UnsupportedNativeInputMember", "@@ Input variable '{0}' from '{1}' has a type the input variable context can't hold (e.g. a static array)"), FText::FromName(It->GetFName()), FText::FromName(ReferencedStruct->GetFName()));
				}
			}
		}
		TArray<FName, TInlineAllocator<4>> UnsupportedInputNames;
		if (const UPropertyBag* NativeInputBag = NativeInputDefaults.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& InputDesc : NativeInputBag->GetPropertyDescs())
			{
				const FAnimNextParamType InputType = FAnimNextParamType::FromPropertyBagPropertyDesc(InputDesc);
				const FRigVMTemplateArgumentType RigVMArgumentType = InputType.ToRigVMTemplateArgument();
				if (!RigVMArgumentType.IsValid() || RigVMArgumentType.IsUnknownType())
				{
					InCompileContext.GetAssetCompileContext().Error(Asset, LOCTEXT("InvalidNativeInputVariableType", "@@ Input variable '{0}' from '{1}' has unsupported variable type '{2}'"), FText::FromName(InputDesc.Name), FText::FromName(ReferencedStruct->GetFName()), FText::FromString(InputType.ToString()));
					UnsupportedInputNames.Add(InputDesc.Name);
				}
			}
		}

		// Unsupported members are left out, like the combined bag and live view gathers do
		if (UnsupportedInputNames.IsEmpty())
		{
			AddInputPropertyBag(NativeInputDefaults, ReferencedStruct);
		}
		else
		{
			FInstancedPropertyBag& SupportedInputDefaults = GeneratedPropertyBags.Add_GetRef(NativeInputDefaults);
			for (const FName& UnsupportedInputName : UnsupportedInputNames)
			{
				SupportedInputDefaults.RemovePropertyByName(UnsupportedInputName);
			}
			AddInputPropertyBag(SupportedInputDefaults, ReferencedStruct);
		}
	}

	FInstancedPropertyBag ReferencedInputPropertyBag;
	ReferencedInputPropertyBag.ReplaceAllPropertiesAndValues(PropertyDescriptions, PropertyDefaultValues);
	return ReferencedInputPropertyBag;
}

FInstancedPropertyBag UUAFRigVMAssetEditorData::GenerateReferencedOutputPropertyBag(const FRigVMCompileSettings& InSettings, const FAnimNextGetVariableCompileContext& InCompileContext) const
{
	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(this);

	TArray<FPropertyBagPropertyDesc> PropertyDescriptions;
	TArray<TConstArrayView<uint8>> PropertyDefaultValues;
	// Required to keep default values from being freed
	TArray<FInstancedPropertyBag> GeneratedPropertyBags;

	// RigVM external variable names must be unique; the first provider to declare a name wins,
	// matching the runtime resolution order. Overlaps report a compile error.
	auto AddOutputPropertyBag = [Asset, &InCompileContext, &PropertyDescriptions, &PropertyDefaultValues](const FInstancedPropertyBag& InPropertyBag, const UUAFRigVMAsset* InProvider)
	{
		const UPropertyBag* PropertyBag = InPropertyBag.GetPropertyBagStruct();
		if (PropertyBag == nullptr)
		{
			return;
		}

		for (const FPropertyBagPropertyDesc& Desc : PropertyBag->GetPropertyDescs())
		{
			const bool bOverlapsOwnOutput = Asset->GetOutputVariableDefaults().FindPropertyDescByName(Desc.Name) != nullptr
				|| Asset->CombinedPropertyBag.FindPropertyDescByName(Desc.Name) != nullptr
				|| Asset->GetInputVariableDefaults().FindPropertyDescByName(Desc.Name) != nullptr
				|| Asset->GetReferencedInputVariableDefaults().FindPropertyDescByName(Desc.Name) != nullptr;
			const bool bOverlapsEarlierProvider = PropertyDescriptions.ContainsByPredicate([&Desc](const FPropertyBagPropertyDesc& ExistingDesc)
			{
				return ExistingDesc.Name == Desc.Name;
			});
			if (bOverlapsOwnOutput || bOverlapsEarlierProvider)
			{
				InCompileContext.GetAssetCompileContext().Error(Asset, LOCTEXT("DuplicateOutputVariableEntries", "Output variable(s) with overlapping Name {0} found in {1}"), FText::FromName(Desc.Name), FText::FromString(InProvider->GetPathName()));
				continue;
			}

			PropertyDescriptions.Add(Desc);
			PropertyDefaultValues.Add(TConstArrayView<uint8>(InPropertyBag.GetValue().GetMemory() + Desc.CachedProperty->GetOffset_ForInternal(), Desc.CachedProperty->GetSize()));
		}
	};

	for (const UUAFRigVMAsset* ReferencedAsset : Asset->GetReferencedVariableAssets())
	{
		if (ReferencedAsset == nullptr)
		{
			continue;
		}

		// The compiled Output bag can lag live declarations, so build from live editor data.
		// The builder holds views into the context - keep it alive as a local.
		const UUAFRigVMAssetEditorData* ReferencedEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(ReferencedAsset);
		FAnimNextRigVMAssetCompileContext CompileContext = { ReferencedEditorData };
		const FAnimNextGetVariableCompileContext VariableCompileContext = ReferencedEditorData->GetVariableCompileContext(InSettings, CompileContext);
		const FInstancedPropertyBag& ReferencedOutputBag = GeneratedPropertyBags.Add_GetRef(UE::UAF::UncookedOnly::FVariableBagBuilder(ReferencedEditorData, VariableCompileContext).BuildOutputVariableDefaults());
		AddOutputPropertyBag(ReferencedOutputBag, ReferencedAsset);
	}

	FInstancedPropertyBag ReferencedOutputPropertyBag;
	ReferencedOutputPropertyBag.ReplaceAllPropertiesAndValues(PropertyDescriptions, PropertyDefaultValues);
	return ReferencedOutputPropertyBag;
}

void UUAFRigVMAssetEditorData::UpgradeDataInterfaces()
{
	TGuardValue<bool> DisableEditorDataNotifications(bSuspendEditorDataNotifications, true);
	TGuardValue<bool> DisableAutoCompile(bAutoRecompileVM, false);

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (NativeInterfaces_DEPRECATED.Num())
	{
		// Iterate over all the native interfaces and add shared variables for them
		for (const UScriptStruct* Struct : NativeInterfaces_DEPRECATED)
		{
			// Translate 'native interface' into the trait data it has become
			FInstancedStruct InstancedStruct(Struct);
			const UScriptStruct* UpgradeStruct = InstancedStruct.Get<FAnimNextNativeDataInterface>().GetUpgradeTraitStruct();
			if(UpgradeStruct)
			{
				AddSharedVariablesStruct(UpgradeStruct, false, false);

				// Remove all old variables
				for (TFieldIterator<FProperty> It(UpgradeStruct); It; ++It)
				{
					const FName VariableName = It->GetFName();

					// Try to find a variable both with and without the 'b' prefix 
					if (It->IsA<FBoolProperty>())
					{
						FString BoolName = VariableName.ToString();
						if (BoolName.RemoveFromStart(TEXT("b")))
						{
							if (UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(FindEntry(*BoolName)))
							{
								RemoveEntry(VariableEntry, false, false);
								continue;
							}
						}
					}

					if (UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(FindEntry(VariableName)))
					{
						RemoveEntry(VariableEntry, false, false);
						continue;
					}
				}
			}
		}

		NativeInterfaces_DEPRECATED.Empty();
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	{
		// Recompile to incorporate any new native interface variables (will create errors, so suppress them)
		TGuardValue<bool> DisableCompilerReports(bSuspendCompilerReports, true);
		RecompileVM();
	}

	// Now replace variable nodes with scoped ones in all graphs, if possible
	for (URigVMGraph* Graph : GetRigVMClient()->GetAllModels(true, true))
	{
		UAnimNextControllerBase* Controller = CastChecked<UAnimNextControllerBase>(GetController(Graph));
		TArray<URigVMNode*> Nodes = Graph->GetNodes();
		for (URigVMNode* Node : Nodes)
		{
			if (URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node))
			{
				const FName OriginalVariableName = VariableNode->GetVariableName();
				FName NewVariableName = OriginalVariableName;
				TArray<FName> VariableNames;
				VariableNames.Add(OriginalVariableName);
				if (VariableNode->GetCPPType() == TEXT("bool"))
				{
					TStringBuilder<128> StringBuilder;
					StringBuilder.Append(TEXT("b"));
					OriginalVariableName.AppendString(StringBuilder);
					VariableNames.Add(StringBuilder.ToString());
				}

				// See if the variable exists in our shared variable entries
				for(UUAFRigVMAssetEntry* Entry : Entries)
				{
					const UObject* AssetOrStruct = nullptr;
					if (UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry))
					{
						for (FName VariableName : VariableNames)
						{
							switch (SharedVariablesEntry->GetType())
							{
							case EAnimNextSharedVariablesType::Asset:
								{
									if (const UUAFRigVMAsset* Asset = SharedVariablesEntry->GetAsset())
									{
										if (Asset->FindVariableDescByName(VariableName) != nullptr)
										{
											AssetOrStruct = Asset;
											NewVariableName = VariableName;
										}
									}
									break;
								}
							case EAnimNextSharedVariablesType::Struct:
								{
									if (const UScriptStruct* Struct = SharedVariablesEntry->GetStruct())
									{
										if (Struct->FindPropertyByName(VariableName) != nullptr)
										{
											AssetOrStruct = Struct;
											NewVariableName = VariableName;
										}
									}
									break;
								}
							}

							if (AssetOrStruct)
							{
								break;
							}
						}
					}

					if (AssetOrStruct)
					{
						Controller->ReplaceVariableNodeWithSharedVariableNode(VariableNode, NewVariableName, AssetOrStruct, false, false);
						break;
					}
				}
			}
		}
	}
}

void UUAFRigVMAssetEditorData::ConditionalPatchFunctionsOnLoad()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UUAFRigVMAssetEditorData::ConditionalPatchFunctionsOnLoad);

	// Mid-remap the store getter lands here; defer WITHOUT consuming the latch so the patch
	// still runs from HandlePackageDone once the remap is done.
	if (GetRigVMClient()->IsRemappingFunctionIdentifiers())
	{
		return;
	}

	if (!bFunctionsPatched)
	{
		ensure(!HasAnyFlags(RF_NeedPostLoad));
		bFunctionsPatched = true;
		GetRigVMClient()->PatchFunctionReferencesOnLoad();
		TMap<URigVMLibraryNode*, FRigVMGraphFunctionHeader> OldHeaders;
		TArray<FName> BackwardsCompatiblePublicFunctions;
		GetRigVMClient()->PatchFunctionsOnLoad(this, BackwardsCompatiblePublicFunctions, OldHeaders);

		RefreshFunctionImplementationGraphs();
	}
}


#undef LOCTEXT_NAMESPACE
