// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UncookedOnlyUtils.h"
#include "BindableValue/UAFBindableOutputTypes.h"

#include "UAFAssetRegistryDataVersion.h"
#include "AnimNextFunctionReference.h"
#include "BindingPropertyUtils.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableUtils.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "RigVMModel/RigVMNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "AnimNextSharedVariableNode.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Compilation/AnimNextGetVariableCompileContext.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Serialization/MemoryReader.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMRegistry.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Entries/AnimNextRigVMAssetEntry.h"
#include "AnimNextUncookedOnlyModule.h"
#include "IAnimNextRigVMExportInterface.h"
#include "Logging/StructuredLog.h"
#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Misc/EnumerateRange.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Variables/AnimNextProgrammaticVariable.h"
#include "Variables/IVariableBindingType.h"
#include "Variables/RigUnit_CopyModuleProxyVariables.h"
#include "WorkspaceAssetRegistryInfo.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariables_EditorData.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/StructDataCache.h"
#include "Variables/UAFNativeInputVariables.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Logging/MessageLog.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "AnimNextExports.h"
#include "UAFCompilationScope.h"
#include "AnimNextSharedVariableNode.h"
#include "ScopedTransaction.h"
#include "Misc/UObjectToken.h"
#include "Styling/SlateIconFinder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "ScopedTransaction.h"
#include "Misc/UObjectToken.h"
#include "RigVMModel/Nodes/RigVMAggregateNode.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Compilation/AnimNextGetFunctionHeaderCompileContext.h"
#include "UObject/PropertyIterator.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/RigVMClient.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AnimNextUncookedOnlyUtils"

namespace UE::UAF::UncookedOnly
{

TAutoConsoleVariable<bool> CVarDumpProgrammaticGraphs(
	TEXT("UAF.DumpProgrammaticGraphs"),
	false,
	TEXT("When true the transient programmatic graphs will be automatically opened for any that are generated."));

TAutoConsoleVariable<bool> CVarHideTraitNodes(
	TEXT("a.UAF.AnimGraph.HideTraitNodes"),
	true,
	TEXT("Block creating the UAF Animation Graph asset and the Run Graph node, from menus and from scripting. ")
	TEXT("Hide the Run Asset and Trait Stack menu entries. ")
	TEXT("Use the UAF node API instead. Existing assets still load, compile and run."));
	
TAutoConsoleVariable<bool> CVarValidatePropertyBagAgainstExternalVariables(
	TEXT("UAF.ValidatePropertyBagAgainstExternalVariables"),
	true,
	TEXT("When true generated (compiled) property bag its properties will be validated against result of calling GetExternalVariables to enforce variable order."));

bool IsRunGraphStruct(const UStruct* InStruct)
{
	// Matched by name and package because this module does not link UAFAnimGraph.
	// Name matching also works off the game thread, before UAFAnimGraph loads, and after Live Coding reinstances the struct.
	static const FLazyName RunGraphV1StructName(TEXT("RigUnit_AnimNextRunAnimationGraph_v1"));
	static const FLazyName RunGraphV2StructName(TEXT("RigUnit_AnimNextRunAnimationGraph_v2"));
	static const FLazyName AnimGraphPackageName(TEXT("/Script/UAFAnimGraph"));

	for (const UStruct* Struct = InStruct; Struct != nullptr; Struct = Struct->GetSuperStruct())
	{
		const FName StructName = Struct->GetFName();
		if ((StructName == RunGraphV1StructName || StructName == RunGraphV2StructName) && Struct->GetPackage()->GetFName() == AnimGraphPackageName)
		{
			return true;
		}
	}

	return false;
}

FName PushHideTraitNodesOverride(bool bInHideTraitNodes)
{
	// Each override gets its own tag, so popping one override leaves any other active override in place.
	static int32 NextOverrideNumber = 0;
	const FName OverrideTag(TEXT("UAFHideTraitNodesOverride"), ++NextOverrideNumber);

	CVarHideTraitNodes->Set(bInHideTraitNodes, IConsoleVariable::FSetContext(ECVF_SetByTemp, OverrideTag));
	ensureMsgf(CVarHideTraitNodes.GetValueOnGameThread() == bInHideTraitNodes,
		TEXT("a.UAF.AnimGraph.HideTraitNodes override to %d did not take effect. A higher priority setter, such as the console, holds the value."),
		bInHideTraitNodes);

	return OverrideTag;
}

void PopHideTraitNodesOverride(FName InOverrideTag)
{
	CVarHideTraitNodes->Unset(ECVF_SetByTemp, InOverrideTag);
}

void FUtils::RecreateVM(UUAFRigVMAsset* InAsset)
{
	if (InAsset->VM == nullptr)
	{
		InAsset->VM = NewObject<URigVM>(InAsset, TEXT("VM"), RF_NoFlags);
	}
	InAsset->VM->Reset(InAsset->ExtendedExecuteContext);
	InAsset->RigVM = InAsset->VM; // Local serialization
}

FVariableBagBuilder::FVariableBagBuilder(const UUAFRigVMAssetEditorData* InEditorData, const FAnimNextGetVariableCompileContext& InCompileContext)
{
	ensureMsgf(InEditorData == InCompileContext.GetOwningAssetEditorData(), TEXT("Crossing RigVM asset with a different asset's compile context. Expect incorrect memory layout / variable generation"));

	struct FStructEntryInfo
	{
		FName Name;
		FAnimNextParamType Type;
		EUAFVariableScope Scope = EUAFVariableScope::Local;
		TConstArrayView<uint8> Value;
		EPropertyFlags PropertyFlags = CPF_NativeAccessSpecifierPrivate | CPF_Edit;
		FGuid Guid;
	};

	// Gather all variables in this asset.
	TMap<FName, int32> EntryInfoIndexMap;
	TArray<FStructEntryInfo> StructEntryInfos;
	const TArray<FAnimNextProgrammaticVariable>& ProgrammaticVariables = InCompileContext.GetProgrammaticVariables();
	StructEntryInfos.Reserve(InEditorData->Entries.Num() + ProgrammaticVariables.Num());

	auto AddVariable = [&InCompileContext, InEditorData, &StructEntryInfos, &EntryInfoIndexMap](const FUAFVariableId& InVariable, const FAnimNextParamType& InType, EUAFVariableScope InScope, TConstArrayView<uint8> InValue, EPropertyFlags InFlags)
	{
		const FRigVMTemplateArgumentType RigVmArgumentType = InType.ToRigVMTemplateArgument();
		if (!RigVmArgumentType.IsValid() || RigVmArgumentType.IsUnknownType())
		{
			InCompileContext.GetAssetCompileContext().VariableError(InVariable, LOCTEXT("InvalidVariableTypeFound", "has unsupported variable type '{0}'"), FText::FromString(InType.ToString()));
			return;
		}

		// Built-in types auto-register; user-defined types need explicit registration.
		if (InType.IsUserDefinedStruct() || InType.IsUserDefinedEnum())
		{
			FRigVMRegistry::Get().FindOrAddType(RigVmArgumentType);
		}

		// Check for conflicts
		if(EntryInfoIndexMap.Contains(InVariable.Name))
		{
			InCompileContext.GetAssetCompileContext().VariableError(InVariable, LOCTEXT("DuplicateVariableFound", "has a duplicate name"));
			return;
		}

		if(!InEditorData->CanDeclareVariableScope(InScope))
		{
			InCompileContext.GetAssetCompileContext().VariableError(InVariable, LOCTEXT("DisallowedVariableScopeFound", "has scope '{0}' which is not allowed on this asset type"), FText::FromString(UEnum::GetValueAsString(InScope)));
			return;
		}

		// A Parameter whose type has no bindable gets no binding row on the nodes that instance the asset.
		if (UE::UAF::IsParameter(InScope) && UE::UAF::BindableValue::FindBindableStructForType(InType) == nullptr)
		{
			InCompileContext.GetAssetCompileContext().VariableWarning(InVariable, LOCTEXT("UnbindableParameterFound", "is a Parameter of type '{0}', which no node can bind, so it behaves as Internal"), FText::FromString(InType.ToString()));
		}

		int32 Index = StructEntryInfos.Add(
			{
				InVariable.Name,
				FAnimNextParamType(InType.GetValueType(), InType.GetContainerType(), InType.GetValueTypeObject()),
				InScope,
				InValue,
				InFlags,
				InVariable.Guid
			});

		EntryInfoIndexMap.Add(InVariable.Name, Index);
	};

	for(UUAFRigVMAssetEntry* Entry : InEditorData->Entries)
	{
		if(const UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			const FAnimNextParamType VarType = VariableEntry->GetType();

			// Skip variables with a missing type object; otherwise the bag entry comes out malformed.
			if(VarType.RequiresTypeObject() && VarType.GetValueTypeObject() == nullptr)
			{
				InCompileContext.GetAssetCompileContext().VariableError(*VariableEntry, LOCTEXT("UnresolvedTypeForVariable", "references a missing type and will be skipped."));
				continue;
			}

			const EUAFVariableScope Scope = VariableEntry->GetVariableScope();

			// Content can carry a real (locator-set) binding on a non-Input scope. An empty
			// binding-type is not a functional binding. The variable still compiles as a plain
			// variable, so the bag layout matches the live variable gathers.
			const FAnimNextVariableBindingData* BindingData = VariableEntry->GetBinding().GetPtr<FAnimNextVariableBindingData>();
			if(Scope != EUAFVariableScope::Input && BindingData != nullptr && BindingData->IsValid())
			{
				// A warning, not an error: an error would skip all bytecode generation and ship a no-op VM
				// in cooked builds. The inert binding only costs that one variable its external feed.
				InCompileContext.GetAssetCompileContext().VariableWarning(*VariableEntry, LOCTEXT("BindingRequiresInputScope", "has a binding but is not Input scope. Bindings are only allowed on Input variables - set the variable's scope to Input, or clear the binding."));
			}

			EPropertyFlags Flags = CPF_Edit;
			if (UE::UAF::IsCrossAssetVisible(Scope))
			{
				Flags |= CPF_NativeAccessSpecifierPublic;
			}
			else
			{
				Flags |= CPF_NativeAccessSpecifierPrivate;
			}

			AddVariable(
				*VariableEntry,
				VarType,
				Scope,
				TConstArrayView<uint8>(VariableEntry->GetValuePtr(), VarType.GetSize()),
				Flags);
		}
	}

	for (const FAnimNextProgrammaticVariable& Variable : ProgrammaticVariables)
	{
		AddVariable(
			Variable,
			Variable.Type,
			Variable.Scope,
			TConstArrayView<uint8>(Variable.GetValuePtr(), Variable.Type.GetSize()),
			CPF_AdvancedDisplay | (UE::UAF::IsCrossAssetVisible(Variable.Scope) ? CPF_NativeAccessSpecifierPublic : CPF_NativeAccessSpecifierPrivate)
		);
	}

	// Sort by size, largest first, for better packing
	StructEntryInfos.Sort([](const FStructEntryInfo& InLHS, const FStructEntryInfo& InRHS)
	{
		if(InLHS.Type.GetSize() != InRHS.Type.GetSize())
		{
			return InLHS.Type.GetSize() > InRHS.Type.GetSize();
		}
		else
		{
			return InLHS.Name.LexicalLess(InRHS.Name);
		}
	});

	// Partition into descs and values for batch bag creation. Input-scope variables
	// compile into their own bag: their storage lives in the root input variable
	// context, not in per-instance containers.
	PropertyDescs.Reserve(StructEntryInfos.Num());
	Values.Reserve(StructEntryInfos.Num());

	for (const FStructEntryInfo& StructEntryInfo : StructEntryInfos)
	{
		const bool bIsInput = StructEntryInfo.Scope == EUAFVariableScope::Input;
		const bool bIsOutput = StructEntryInfo.Scope == EUAFVariableScope::Output;
		TArray<FPropertyBagPropertyDesc>& TargetDescs = bIsInput ? InputPropertyDescs : (bIsOutput ? OutputPropertyDescs : PropertyDescs);
		TArray<TConstArrayView<uint8>>& TargetValues = bIsInput ? InputValues : (bIsOutput ? OutputValues : Values);

		FPropertyBagPropertyDesc& Desc = TargetDescs.Emplace_GetRef(StructEntryInfo.Name, StructEntryInfo.Type.GetContainerType(), StructEntryInfo.Type.GetValueType(), StructEntryInfo.Type.GetValueTypeObject(), StructEntryInfo.PropertyFlags);
		Desc.ID = StructEntryInfo.Guid;
		TargetValues.Add(StructEntryInfo.Value);
	}
}

FInstancedPropertyBag FVariableBagBuilder::BuildVariableDefaults() const
{
	FInstancedPropertyBag VariableDefaults;
	if(PropertyDescs.Num() > 0)
	{
		const EPropertyBagResult Result = VariableDefaults.ReplaceAllPropertiesAndValues(PropertyDescs, Values);
		check(Result == EPropertyBagResult::Success);
	}
	return VariableDefaults;
}

FInstancedPropertyBag FVariableBagBuilder::BuildInputVariableDefaults() const
{
	FInstancedPropertyBag InputVariableDefaults;
	if(InputPropertyDescs.Num() > 0)
	{
		const EPropertyBagResult Result = InputVariableDefaults.ReplaceAllPropertiesAndValues(InputPropertyDescs, InputValues);
		check(Result == EPropertyBagResult::Success);
	}
	return InputVariableDefaults;
}

FInstancedPropertyBag FVariableBagBuilder::BuildOutputVariableDefaults() const
{
	FInstancedPropertyBag Defaults;
	if (!OutputPropertyDescs.IsEmpty())
	{
		const EPropertyBagResult Result = Defaults.ReplaceAllPropertiesAndValues(OutputPropertyDescs, OutputValues);
		check(Result == EPropertyBagResult::Success);
	}
	return Defaults;
}

void FUtils::CompileVariables(const FRigVMCompileSettings& InSettings, UUAFRigVMAsset* InAsset, FAnimNextGetVariableCompileContext& OutCompileContext)
{
	check(InAsset);

	UUAFRigVMAssetEditorData* EditorData = GetEditorData<UUAFRigVMAssetEditorData>(InAsset);

	// Gather programmatic variables regenerated each compile
	// TODO when we need support for this, the variables will have to be available for FUtils::GetExternalVariables as well to keep them in sync with property bag
	//EditorData->OnPreCompileGetProgrammaticVariables(InSettings, OutCompileContext);

	const FVariableBagBuilder BagBuilder(EditorData, OutCompileContext);
	InAsset->VariableDefaults = BagBuilder.BuildVariableDefaults();
	InAsset->InputVariableDefaults = BagBuilder.BuildInputVariableDefaults();
	InAsset->OutputVariableDefaults = BagBuilder.BuildOutputVariableDefaults();
	InAsset->RebuildVariableNameIndex();

	// Record the declared scope of every variable (both bags) for runtime access checks
	InAsset->VariableScopes.Reset();
	EditorData->ForEachEntryOfType<UAnimNextVariableEntry>([InAsset](const UAnimNextVariableEntry* VariableEntry)
	{
		InAsset->VariableScopes.Add(VariableEntry->GetVariableName(), VariableEntry->GetVariableScope());
		return true;
	});
	for (const FAnimNextProgrammaticVariable& Variable : OutCompileContext.GetProgrammaticVariables())
	{
		InAsset->VariableScopes.Add(Variable.GetVariableName(), Variable.Scope);
	}

	TSet<const UUAFRigVMAsset*> SharedVariableAssets;
	TSet<const UScriptStruct*> SharedVariableStructs;
	TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>> SharedVariableRigVMAssets;
	
	// Set of SharedVariable Assets and structs, retrieved by recursively following references
	TSet<const UUAFRigVMAsset*> RecursiveSharedVariableAssets;
	TSet<const UScriptStruct*> RecursiveSharedVariableStructs;
	TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>> RecursiveSharedVariableRigVMAssets;

	for(UUAFRigVMAssetEntry* Entry : EditorData->Entries)
	{
		if(UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			auto SharedAssetEntryError = [InAsset, EditorData, SharedVariablesEntry, &OutCompileContext](const FText& InMessage)
			{
				TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData = EditorData;
				TWeakObjectPtr<UUAFSharedVariablesEntry> WeakEntry = SharedVariablesEntry;
					
				TSharedRef<FTokenizedMessage> Message = FTokenizedMessage::Create(EMessageSeverity::Error);
				Message->AddToken(FUObjectToken::Create(InAsset));
				Message->AddText(LOCTEXT("InvalidSharedVariableEntryFound", "Invalid shared variables entry found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString()));
				Message->AddToken(FActionToken::Create(LOCTEXT("RemoveSharedVariablesEntry", "Remove Shared Variables entry"), LOCTEXT("RemoveSharedVariablesEntryDesc", "Removes the Shared Variables entry from the asset."), FOnActionTokenExecuted::CreateLambda([WeakEditorData, WeakEntry]()
					{
						UUAFRigVMAssetEditorData* EditorData = WeakEditorData.Get();
						UUAFSharedVariablesEntry* Entry = WeakEntry.Get();
						if (EditorData && Entry)
						{
							FScopedTransaction Transaction(LOCTEXT("RemoveSharedVariablesTransactionDesc", "Removing Shared Variables entry"));
							EditorData->RemoveEntry(Entry);
						}						
					
					}), true));						


				OutCompileContext.GetAssetCompileContext().Message(Message);
			};
			
			switch (SharedVariablesEntry->GetType())
			{
			case EAnimNextSharedVariablesType::Asset:
				{
					const UUAFSharedVariables* SharedVariablesAsset = SharedVariablesEntry->GetAsset();
					if (SharedVariablesAsset == nullptr)
					{
						SharedAssetEntryError(FText::Format(LOCTEXT("InvalidSharedVariableAssetFound", "Invalid shared variables asset found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString())));
						continue;
					}

					if (SharedVariableAssets.Contains(SharedVariablesAsset))
					{
						SharedAssetEntryError(FText::Format(LOCTEXT("DuplicateSharedVariableAssetFound", "Duplicate shared variables asset found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString())));
						continue;
					}
					
					RetrieveReferencedSharedVariableSources(SharedVariablesAsset, RecursiveSharedVariableAssets, RecursiveSharedVariableStructs, RecursiveSharedVariableRigVMAssets);
					
					if (RecursiveSharedVariableAssets.Remove(InAsset) != 0)
					{
						OutCompileContext.GetAssetCompileContext().Warning(InAsset, LOCTEXT("RecursiveCircularReference", "@@ is recursively referenced by its own Shared Variable Asset reference {0} - chain should be broken."), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString()));
					}

					SharedVariableAssets.Add(SharedVariablesAsset);
					break;
				}
			case EAnimNextSharedVariablesType::Struct:
				{
					const UScriptStruct* SharedVariablesStruct = SharedVariablesEntry->GetStruct();
					if (SharedVariablesStruct == nullptr)
					{
						SharedAssetEntryError(FText::Format(LOCTEXT("InvalidSharedVariableStructFound", "Invalid shared variables struct found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString())));
						continue;
					}

					if (SharedVariableStructs.Contains(SharedVariablesStruct))
					{
						SharedAssetEntryError(FText::Format(LOCTEXT("DuplicateSharedVariableStructFound", "Duplicate shared variables struct found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString())));
						continue;
					}

					SharedVariableStructs.Add(SharedVariablesStruct);
					break;
				}
			case EAnimNextSharedVariablesType::RigVMAsset:
				{
					TScriptInterface<const IRigVMRuntimeAssetInterface> RigVMRuntimeAssetInterface = SharedVariablesEntry->GetRigVMAsset();
					if (RigVMRuntimeAssetInterface == nullptr)
					{
						SharedAssetEntryError(FText::Format(LOCTEXT("InvalidSharedVariableRigVMAssetFound", "Invalid shared variables rig VM asset found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString())));
						continue;
					}

					if (SharedVariableRigVMAssets.Contains(RigVMRuntimeAssetInterface))
					{
						SharedAssetEntryError(FText::Format(LOCTEXT("DuplicateSharedVariableRigVMAssetFound", "Duplicate shared variables struct found ({0})"), FText::FromString(SharedVariablesEntry->GetObjectPath().ToString())));
						continue;
					}

					SharedVariableRigVMAssets.Add(RigVMRuntimeAssetInterface);
					break;
				}
			}
		}
	}

	SharedVariableAssets.Append(RecursiveSharedVariableAssets);
	SharedVariableStructs.Append(RecursiveSharedVariableStructs);
	SharedVariableRigVMAssets.Append(RecursiveSharedVariableRigVMAssets);

	// Set shared variable assets/structs before we setup variables as GetExternalVariablesImpl relies on these
	if (SharedVariableAssets.Num() > 0)
	{
		InAsset->ReferencedVariableAssets = SharedVariableAssets.Array();
	}
	else
	{
		InAsset->ReferencedVariableAssets.Empty();
	}

	if (SharedVariableStructs.Num() > 0)
	{
		InAsset->ReferencedVariableStructs = SharedVariableStructs.Array();
	}
	else
	{
		InAsset->ReferencedVariableStructs.Empty();
	}

	if (SharedVariableRigVMAssets.Num() > 0)
	{
		InAsset->ReferencedVariableRigVMAssets = SharedVariableRigVMAssets.Array();
	}
	else
	{
		InAsset->ReferencedVariableRigVMAssets.Empty();
	}

	// Rebuild the combined property bags used for stable properties. Runtime reads only the
	// referenced-input snapshot, so the external set matches this asset's bytecode regardless
	// of provider compile state.
	InAsset->CombinedPropertyBag = EditorData->GenerateCombinedPropertyBag(InSettings, OutCompileContext);
	InAsset->ReferencedInputVariableDefaults = EditorData->GenerateReferencedInputPropertyBag(InSettings, OutCompileContext);
	InAsset->ReferencedOutputVariableDefaults = EditorData->GenerateReferencedOutputPropertyBag(InSettings, OutCompileContext);

	TSet<FName> ExternalVariableNames;
	// Internal/Input collisions keep first-declaration-wins. Any collision involving Output is an error.
	for (const FInstancedPropertyBag* Bag : { &InAsset->CombinedPropertyBag, &InAsset->InputVariableDefaults,
		&InAsset->ReferencedInputVariableDefaults })
	{
		if (const UPropertyBag* Layout = Bag->GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : Layout->GetPropertyDescs())
			{
				ExternalVariableNames.Add(Desc.Name);
			}
		}
	}
	for (const FInstancedPropertyBag* Bag : { &InAsset->OutputVariableDefaults, &InAsset->ReferencedOutputVariableDefaults })
	{
		if (const UPropertyBag* Layout = Bag->GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : Layout->GetPropertyDescs())
			{
				if (ExternalVariableNames.Contains(Desc.Name))
				{
					OutCompileContext.GetAssetCompileContext().Error(InAsset,
						LOCTEXT("DuplicateExternalVariableName", "Variable '{0}' is ambiguous across variable scopes/providers."),
						FText::FromName(Desc.Name));
				}
				ExternalVariableNames.Add(Desc.Name);
			}
		}
	}

	// Recompilation of the variables invalidates the cached data
	InAsset->CachedExternalVariables.Reset();

	// Rebuild external variables. The external set appends Input-scope variables after the
	// Internal/Local set. Get nodes can then bind to them even when the asset has no
	// Internal/Local variables.
	TArray<FRigVMExternalVariable> VMExternalVariables = InAsset->GetExternalVariablesImpl(false);
	if (VMExternalVariables.Num() > 0)
	{
		InAsset->VM->SetExternalVariableDefs(VMExternalVariables);
	}
	else
	{
		InAsset->VM->ClearExternalVariables(InAsset->ExtendedExecuteContext);
	}

	EditorData->bHasCompiledVariables = true;

	if (CVarValidatePropertyBagAgainstExternalVariables.GetValueOnAnyThread())
	{
		// Compilation might have failed
		if (const UPropertyBag* PropertyBag = InAsset->CombinedPropertyBag.GetPropertyBagStruct())
		{
			TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = PropertyBag->GetPropertyDescs();
			TArray<FRigVMExternalVariable> ExternalVariables;
			GetExternalVariables(EditorData, ExternalVariables);

			const int32 NumDescriptions = PropertyDescs.Num();
			if (ensure(NumDescriptions == ExternalVariables.Num()))
			{
				for (int32 Index = 0; Index < NumDescriptions; ++Index)
				{
					const FPropertyBagPropertyDesc& Desc = PropertyDescs[Index];
					const FRigVMExternalVariable& Variable = ExternalVariables[Index];
					ensureMsgf(Desc.Name == Variable.GetName(),
						TEXT("Mismatch between compiled property bag variable name %s and external variable entry at same index %s"),
						*Desc.Name.ToString(), *Variable.GetName().ToString());
				}
			}
		}

	}

	// Validate injection site
	InAsset->DefaultInjectionSite.Reset();

	if(!EditorData->DefaultInjectionSiteReference.IsNone())
	{
		if (!InAsset->DefaultInjectionSite.IsValid())
		{
			OutCompileContext.GetAssetCompileContext().Error(InAsset, LOCTEXT("MissingDefaultInjectionSiteError", "@@ Could not find default injection site: {0}"), FText::FromName(EditorData->DefaultInjectionSiteReference.GetName()));
		}
		else
		{
			// Warn about using the deprecated name-based path
			if (EditorData->DefaultInjectionSiteReference.GetObject() == nullptr)
			{
				OutCompileContext.GetAssetCompileContext().Warning(InAsset, LOCTEXT("DeprecatedNamedInjectionSiteWarning", "@@ Default injection site '{0}' uses a name-based reference. Please select a full reference to an asset's variable."), FText::FromName(EditorData->DefaultInjectionSiteReference.GetName()));
			}

			InAsset->DefaultInjectionSite = EditorData->DefaultInjectionSiteReference; 
		}
	}
}

// Helper function to sort ExternalVariables according to property-size/name without needing to rely on RigVMRegistry (which is too slow)
template<typename SortType, typename ValueType, class SortPredicate>
void SortByValuesArray(TArrayView<SortType> ToSort, TConstArrayView<ValueType> Values, const SortPredicate& SortPred)
{
	const int32 NumValues = Values.Num();
	if (!ensureMsgf(ToSort.Num() == NumValues, TEXT("Values array must have same length as ToSort array, but did not (%d vs %d)"), NumValues, ToSort.Num()))
	{
		return;
	}

	// make a reference array of indices, that we will sort based on values
	TArray<int32> Indices;
	Indices.SetNumUninitialized(NumValues);
	for (int32 Idx = 0; Idx < NumValues; ++Idx)
	{
		Indices[Idx] = Idx;
	}
	
	Indices.Sort([&SortPred, &Values](int32 IdxA, int32 IdxB)
	{
		return SortPred(Values[IdxA], Values[IdxB]);
	});

	// swap the ToSort array to follow the ordering of the reference array
	for (int32 Idx = 0; Idx < NumValues; ++Idx)
	{
		int32 SwapFromIndex = Indices[Idx];
		while (SwapFromIndex < Idx)
		{
			SwapFromIndex = Indices[SwapFromIndex];
		}

		if (SwapFromIndex != Idx)
		{
			Swap(ToSort[Idx], ToSort[SwapFromIndex]);
		}
	}
}

// Builds the external variable set from live editor data - the fallback when the compiled
// property bags are stale. bIncludeInputScope adds Input-scope variables for load/edit-time
// node repopulation. Leave it false to match the compiled (Input-excluding) property bags 1:1.
void FUtils::GetExternalVariables(const UUAFRigVMAssetEditorData* EditorData, TArray<FRigVMExternalVariable>& OutVariables, bool bIncludeInputScope)
{
	// Only the Input-scope set is hot during load-time repopulation - cache just that variant
	if (EditorData->bScopedExternalVariableCachingEnabled && bIncludeInputScope)
	{
		if (EditorData->ScopeCachedExternalVariables.IsSet())
		{
			OutVariables.Append(EditorData->ScopeCachedExternalVariables.GetValue());
			return;
		}
	}

	GetInternalVariables(EditorData, OutVariables, bIncludeInputScope);

	TSet<const UScriptStruct*> ReferencedVariableStructs;
	TSet<const UUAFRigVMAsset*> ReferencedSharedVariableAssets;
	TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>> ReferencedSharedVariableRigVMAssets;

	TSet<const UUAFRigVMAsset*> RecursiveSharedVariableAssets;
	TSet<const UScriptStruct*> RecursiveSharedVariableStructs;
	TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>> RecursiveSharedVariableRigVMAssets;

	for(UUAFRigVMAssetEntry* Entry : EditorData->Entries)
	{
		if(UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			switch (SharedVariablesEntry->GetType())
			{
			case EAnimNextSharedVariablesType::Asset:
				{
					if (const UUAFSharedVariables* SharedVariablesAsset = SharedVariablesEntry->GetAsset())
					{
						RetrieveReferencedSharedVariableSources(SharedVariablesAsset, RecursiveSharedVariableAssets, RecursiveSharedVariableStructs, RecursiveSharedVariableRigVMAssets);
						ReferencedSharedVariableAssets.Add(SharedVariablesAsset);
					}
					break;
				}
			case EAnimNextSharedVariablesType::Struct:
				{
					if (const UScriptStruct* SharedVariablesStruct = SharedVariablesEntry->GetStruct())
					{
						ReferencedVariableStructs.Add(SharedVariablesStruct);
					}
					break;
				}
			case EAnimNextSharedVariablesType::RigVMAsset:
				{
					ReferencedSharedVariableRigVMAssets.Add(SharedVariablesEntry->GetRigVMAsset());
					break;
				}
			default:
				checkNoEntry();
			}
		}
	}

	ReferencedSharedVariableAssets.Append(RecursiveSharedVariableAssets);
	ReferencedVariableStructs.Append(RecursiveSharedVariableStructs);
	ReferencedSharedVariableRigVMAssets.Append(RecursiveSharedVariableRigVMAssets);
	
	// Append each _sorted_ set of referenced shared asset variables
	for (const UUAFRigVMAsset* ReferencedVariableAsset : ReferencedSharedVariableAssets)
	{
		GetInternalVariables(GetEditorData<const UUAFRigVMAssetEditorData>(ReferencedVariableAsset), OutVariables, bIncludeInputScope);
	}
	
	// Append each set of referenced shared struct variables, sorted by their property offset (can differ from its declaration)
	for (const UScriptStruct* ReferencedVariableStruct : ReferencedVariableStructs)
	{
		TSharedRef<UE::UAF::FStructDataCache> StructData = UE::UAF::FStructDataCache::GetStructInfo(ReferencedVariableStruct);
		TArray<int32> PropertyOffsets;
		TArray<FRigVMExternalVariable> StructVariables;
		for (TFieldIterator<FProperty> It(ReferencedVariableStruct); It; ++It)
		{
			const FProperty* Property = *It;

			// Input-scope members live in the input variable context, matching the asset handling above
			if (!bIncludeInputScope && StructData->GetVariableScope(Property->GetFName()) == EUAFVariableScope::Input)
			{
				continue;
			}

			// Validate before building the external variable: Make() asserts on member types with no
			// RigVM representation (e.g. FText). The compiled-bag gather skips such members; this gather
			// must skip the same set to keep the layouts aligned.
			const FAnimNextParamType ParamType = FAnimNextParamType::FromProperty(Property);
			const FRigVMTemplateArgumentType RigVMArgumentType = ParamType.ToRigVMTemplateArgument();
			if (!RigVMArgumentType.IsValid() || RigVMArgumentType.IsUnknownType())
			{
				UE_LOGF(LogRigVM, Error, "%ls: Property '%ls' of type '%ls' is not valid.", *ReferencedVariableStruct->GetName(), *Property->GetName(), *Property->GetCPPType());
				continue;
			}

			const FGuid Guid = IAnimNextUncookedOnlyModule::Get().GetVariableGuidByName(Property->GetFName(), ReferencedVariableStruct);
			const FRigVMExternalVariable Variable = FRigVMExternalVariable::Make(Guid, Property, nullptr);
			if (!Variable.IsValid(true))
			{
				UE_LOGF(LogRigVM, Error, "%ls: Property '%ls' of type '%ls' is not valid.", *ReferencedVariableStruct->GetName(), *Property->GetName(), *Property->GetCPPType());
				continue;
			}

			StructVariables.Add(Variable);
			PropertyOffsets.Add(It->GetOffset_ForInternal());
		}

		SortByValuesArray(MakeArrayView(StructVariables), MakeConstArrayView(PropertyOffsets),
			[](const int32 OffsetA, const int32 OffsetB) -> bool
				{
					return OffsetA < OffsetB;
				});

		OutVariables.Append(StructVariables);
	}

	for (TScriptInterface<const IRigVMRuntimeAssetInterface> ReferencedVariableRigVMAsset : ReferencedSharedVariableRigVMAssets)
	{
		if (ReferencedVariableRigVMAsset.GetInterface())
		{
			TArray<FRigVMExternalVariable> RigVMExternalVariables = const_cast<IRigVMRuntimeAssetInterface*>(ReferencedVariableRigVMAsset.GetInterface())->GetExternalVariables();
			OutVariables.Append(RigVMExternalVariables);
		}
	}

	// Referenced sources can carry overlapping names. The compile keeps the first occurrence
	// in the combined bag, so keep the first occurrence here too.
	TSet<FName> SeenNames;
	SeenNames.Reserve(OutVariables.Num());
	for (int32 VariableIndex = 0; VariableIndex < OutVariables.Num(); )
	{
		bool bAlreadySeen = false;
		SeenNames.Add(OutVariables[VariableIndex].GetName(), &bAlreadySeen);
		if (bAlreadySeen)
		{
			OutVariables.RemoveAt(VariableIndex);
		}
		else
		{
			++VariableIndex;
		}
	}
	
	if (EditorData->bScopedExternalVariableCachingEnabled && bIncludeInputScope)
	{
		EditorData->ScopeCachedExternalVariables = OutVariables;
	}
}

void FUtils::GetInternalVariables(const UUAFRigVMAssetEditorData* EditorData, TArray<FRigVMExternalVariable>& OutVariables, bool bIncludeInputScope)
{
	TArray<TPair<FName, FAnimNextParamType>> VariableInfo;
	TArray<FRigVMExternalVariable> AssetVariables;
	EditorData->ForEachEntryOfType<UAnimNextVariableEntry>([AssetName = EditorData->GetAssetName(), bIncludeInputScope, &AssetVariables, &VariableInfo](const UAnimNextVariableEntry* Entry)
	{
		// Input-scope variables live in the root input variable context, not the instance layout;
		// exclude them to match the compiled property bags. bIncludeInputScope keeps them so Get
		// nodes resolve during load/edit.
		if (!bIncludeInputScope && UE::UAF::IsExternallyAccessible(Entry->GetVariableScope()))
		{
			return true;
		}

		const FAnimNextParamType& EntryType = Entry->GetType();

		// Skip variables whose type object is missing - to prevent downstream breakage due to invalid type
		if (EntryType.RequiresTypeObject() && EntryType.GetValueTypeObject() == nullptr)
		{
			UE_LOGF(LogRigVM, Warning, "%ls: variable '%ls' references a missing type and will be skipped.", *AssetName, *Entry->GetName());
			return true;
		}

		const FRigVMExternalVariable Variable = FRigVMExternalVariable::Make(Entry->GetGuid(), Entry->GetVariableName(), EntryType.ToString(), const_cast<UObject*>(EntryType.GetValueTypeObject()), UE::UAF::IsCrossAssetVisible(Entry->GetVariableScope()), false);
		if (!Variable.IsValid(true))
		{
			UE_LOGF(LogRigVM, Error, "%ls: Property '%ls' of type '%ls' is not valid.", *AssetName, *Entry->GetName(), *Variable.GetExtendedCPPType().ToString());
			return true;
		}

		VariableInfo.Add({Entry->GetVariableName(), EntryType });

		AssetVariables.Add(Variable);
		return true;
	});

	// Handle programmatically generated variables
	{
		FAnimNextRigVMAssetCompileContext CompileContext = { EditorData };
		FRigVMCompileSettings Settings;
		const FAnimNextGetVariableCompileContext GetVariableCompileContext = EditorData->GetVariableCompileContext(Settings, CompileContext);
		for (const FAnimNextProgrammaticVariable& ProgrammaticVariable : GetVariableCompileContext.GetProgrammaticVariables())
		{
			if (!bIncludeInputScope && UE::UAF::IsExternallyAccessible(ProgrammaticVariable.Scope))
			{
				continue;
			}

			const FAnimNextParamType& VariableType = ProgrammaticVariable.GetType();
			if (VariableType.RequiresTypeObject() && VariableType.GetValueTypeObject() == nullptr)
			{
				UE_LOGF(LogRigVM, Warning, "%ls: programmatic variable '%ls' references a missing type and will be skipped.", *EditorData->GetAssetName(), *ProgrammaticVariable.GetVariableName().ToString());
				continue;
			}
			VariableInfo.Add({ProgrammaticVariable.GetVariableName(), VariableType});
			AssetVariables.Add(FRigVMExternalVariable::Make(ProgrammaticVariable.GetGuid(), ProgrammaticVariable.GetVariableName(), VariableType.ToString(), const_cast<UObject*>(VariableType.GetValueTypeObject()), false, false));
		}
	}

	SortByValuesArray(MakeArrayView(AssetVariables), MakeConstArrayView(VariableInfo),
		[](const TPair<FName, FAnimNextParamType>& A, const TPair<FName, FAnimNextParamType>& B)-> bool
			{
				if (A.Value.GetSize() != B.Value.GetSize())
				{
					return A.Value.GetSize() > B.Value.GetSize();
				}

				return A.Key.LexicalLess(B.Key);
			});
	OutVariables.Append(AssetVariables);
}

void FUtils::RetrieveReferencedSharedVariableSources(const UUAFRigVMAsset* InAsset, TSet<const UUAFRigVMAsset*>& ReferencedVariableAssets, TSet<const UScriptStruct*>& ReferencedVariableStructs, TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>>& ReferencedVariableRigVMAssets)
{
	const UUAFRigVMAssetEditorData* EditorData = GetEditorData<UUAFRigVMAssetEditorData>(InAsset);
	EditorData->ForEachEntryOfType<UUAFSharedVariablesEntry>(
		[&ReferencedVariableAssets, &ReferencedVariableStructs, &ReferencedVariableRigVMAssets](const UUAFSharedVariablesEntry* Entry)
			{
				if (Entry->Asset)
				{
					ensure(!Entry->HasAllFlags(RF_NeedPostLoad));
					bool IsAlreadyInSet = false;
					ReferencedVariableAssets.Add(Entry->Asset, &IsAlreadyInSet);
					if (!IsAlreadyInSet)
					{
						// We added an element, recurse
						RetrieveReferencedSharedVariableSources(Entry->Asset.Get(), ReferencedVariableAssets, ReferencedVariableStructs,
							ReferencedVariableRigVMAssets);
					}
				}
				else if (Entry->Struct)
				{
					ReferencedVariableStructs.Add(Entry->Struct);
				}
				else if (Entry->RigVMAsset)
				{
					ReferencedVariableRigVMAssets.Add(Entry->RigVMAsset);
				}
				return true;
			});
}

bool FUtils::RepairFunctionReferenceByName(FAnimNextFunctionReference& InOutReference, const UUAFRigVMAsset* InAsset, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders)
{
#if WITH_EDITORONLY_DATA
	// EventName is the mangled call name ("__InternalCall_<Function>"); headers carry the bare name.
	if (InOutReference.GetEventName().IsNone() || InAsset == nullptr || InAsset->HasAnyFlags(RF_NeedLoad))
	{
		return false;
	}
	const FName FunctionName(*InOutReference.GetDisplayName());
	if (FunctionName.IsNone())
	{
		return false;
	}

	// Only repair a reference that belongs to this asset: a copy keeps the source's object name, so the reference may still name
	// the source counterpart of the asset being fixed. A genuinely different asset is left alone.
	const UObject* ReferencedObject = InOutReference.GetObject().Get();

	// An ownerless reference names an external public function by Guid alone; rebinding it by name would retarget it.
	if (ReferencedObject == nullptr)
	{
		return false;
	}
	if (ReferencedObject != InAsset && ReferencedObject->GetFName() != InAsset->GetFName())
	{
		return false;
	}

	// Same object name is not proof of being this asset's source counterpart; if the referenced asset still owns the function, leave it.
	if (ReferencedObject != InAsset && DoesFunctionExistInLiveLibrary(InOutReference))
	{
		return false;
	}

	// Headers come from the caller: what duplication published, or the asset's own store. Gathering an asset's exports here would
	// compile it, which dominated the cost of a copy.
	const TMap<FGuid, FRigVMGraphFunctionHeader>& PublishedHeaders = InPublishedHeaders;
	const FGuid StoredGuid = InOutReference.GetFunctionGuid();

	// Already a function the copy produced: nothing to fix, and this keeps the pass idempotent.
	if (PublishedHeaders.Contains(StoredGuid))
	{
		return false;
	}

	// Functions of this asset are the ones whose host lives inside it ("<AssetPath>:EditorData").
	const FString AssetPathName = InAsset->GetPathName();
	const FRigVMGraphFunctionHeader* Found = nullptr;
	for (const TPair<FGuid, FRigVMGraphFunctionHeader>& Pair : PublishedHeaders)
	{
		// Anchored prefix: the asset path must be followed by ':' or end the string, else "/Pkg/A.A" matches "/Pkg/A.ABC:EditorData".
		const FString HostPathString = Pair.Value.LibraryPointer.GetHostPath().ToString();
		const bool bHostBelongsToAsset = HostPathString.StartsWith(AssetPathName, ESearchCase::CaseSensitive)
			&& (HostPathString.Len() == AssetPathName.Len() || HostPathString[AssetPathName.Len()] == TEXT(':'));
		if (Pair.Value.Name == FunctionName && bHostBelongsToAsset)
		{
			Found = &Pair.Value;
			break;
		}
	}

	if (Found == nullptr || !Found->IsValid() || Found->LibraryPointer.GetGuid() == StoredGuid)
	{
		return false;
	}

	InOutReference = FAnimNextFunctionReference::FromHeader(*Found, InAsset);
	return true;
#else
	return false;
#endif
}

bool FUtils::RemapDuplicatedFunctionReferenceGuid(FAnimNextFunctionReference& InOutReference, const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders, const UUAFRigVMAsset* InPreferredAsset)
{
	if (InOutReference.IsNone() || InFunctionGuidOldToNew.IsEmpty())
	{
		return false;
	}

	// Duplication re-GUIDs every function and re-aims references inside the RigVM model, but a binding stores its target's Guid
	// where the model cannot see it; left alone it names the source's function and resolves to nothing once the copy stands alone.
	const FGuid StoredGuid = InOutReference.GetFunctionGuid();
	const FGuid* NewGuid = InFunctionGuidOldToNew.Find(StoredGuid);
	if (NewGuid == nullptr || *NewGuid == StoredGuid)
	{
		// The map only knows Guids duplication re-stamped. A Guid stale before the copy matches nothing, and ResolveFunctionHeader
		// only falls back to the name for an invalid Guid, not a stale one, so repair by name here.
		return RepairFunctionReferenceByName(InOutReference, InPreferredAsset, InPublishedHeaders);
	}

	// The published header is the source of truth; searching a store would compile that asset, and it may still be the source.
	FRigVMGraphFunctionHeader NewHeader;
	if (const FRigVMGraphFunctionHeader* Published = InPublishedHeaders.Find(*NewGuid))
	{
		if (Published->IsValid())
		{
			NewHeader = *Published;
		}
	}

	if (!NewHeader.IsValid())
	{
		// A new Guid without a published header: fall back to the name rather than leave the reference on the source.
		return RepairFunctionReferenceByName(InOutReference, InPreferredAsset, InPublishedHeaders);
	}

	// The owner must be the UAF asset, not its EditorData host: ResolveFunctionHeader's fast path casts the owner to UUAFRigVMAsset,
	// and a failed cast sends every later resolution through the asset-registry scan (about 100x slower).
	const UObject* NewOwner = NewHeader.LibraryPointer.GetHostPath().GetWithoutSubPath().ResolveObject();
	if (NewOwner == nullptr)
	{
		NewOwner = InOutReference.GetObject().Get();
	}
	if (NewOwner == nullptr)
	{
		NewOwner = InPreferredAsset;
	}

	// FromHeader is the only sanctioned way to author a reference; it keeps name and variant consistent with the new identity.
	InOutReference = FAnimNextFunctionReference::FromHeader(NewHeader, NewOwner);
	return true;
}

void FUtils::CompileVariableBindings(const FRigVMCompileSettings& InSettings, UUAFRigVMAsset* InAsset, TArray<URigVMGraph*>& OutGraphs)
{
	CompileVariableBindingsInternal(InSettings, InAsset, OutGraphs, true);
	CompileVariableBindingsInternal(InSettings, InAsset,  OutGraphs, false);
}

void FUtils::CompileVariableBindingsInternal(const FRigVMCompileSettings& InSettings, UUAFRigVMAsset* InAsset, TArray<URigVMGraph*>& OutGraphs, bool bInThreadSafe)
{
	check(InAsset);

	FModule& Module = FModuleManager::LoadModuleChecked<FModule>("UAFUncookedOnly");
	UUAFRigVMAssetEditorData* EditorData = GetEditorData(InAsset);
	TMap<IVariableBindingType*, TArray<IVariableBindingType::FBindingGraphInput>> BindingGroups;

	for(const UUAFRigVMAssetEntry* Entry : EditorData->Entries)
	{
		auto AddBindingForEntry = [bInThreadSafe, &Module, &BindingGroups](const IUAFRigVMVariableInterface* InVariable)
		{
			TConstStructView<FAnimNextVariableBindingData> Binding = InVariable->GetBinding();
			if(!Binding.IsValid() || !Binding.Get<FAnimNextVariableBindingData>().IsValid())
			{
				return;
			}

			// A binding on a non-Input variable is inert; executing it would write a scope that forbids
			// external feeds
			if(InVariable->GetVariableScope() != EUAFVariableScope::Input)
			{
				return;
			}

			if(Binding.Get<FAnimNextVariableBindingData>().IsThreadSafe() != bInThreadSafe)
			{
				return;
			}

			TSharedPtr<IVariableBindingType> BindingType = Module.FindVariableBindingType(Binding.GetScriptStruct());
			if(!BindingType.IsValid())
			{
				return;
			}

			TArray<IVariableBindingType::FBindingGraphInput>& Group = BindingGroups.FindOrAdd(BindingType.Get());
			FRigVMTemplateArgumentType RigVMArg = InVariable->GetType().ToRigVMTemplateArgument();
			Group.Add({ InVariable->GetVariableName(), RigVMArg.GetBaseCPPType(), RigVMArg.CPPTypeObject, Binding});
		};
		
		if(const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(Entry))
		{
			AddBindingForEntry(Variable);
		}
		else if (const UUAFSharedVariablesEntry* SharedVariables = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			if (const UUAFRigVMAsset* SharedVariablesAsset = SharedVariables->GetAsset())
			{
				const UUAFRigVMAssetEditorData* SharedVariablesEditorData = GetEditorData<const UUAFRigVMAssetEditorData>(SharedVariablesAsset);
				for(const UUAFRigVMAssetEntry* SharedVariablesEntry : SharedVariablesEditorData->Entries)
				{
					if(const IUAFRigVMVariableInterface* SharedVariable = Cast<IUAFRigVMVariableInterface>(SharedVariablesEntry))
					{
						AddBindingForEntry(SharedVariable);
					}
				}
			}
		}
	}

	const bool bHasBindings = BindingGroups.Num() > 0;
	const bool bHasPublicVariablesToCopy = EditorData->IsA<UUAFSystem_EditorData>() && EditorData->HasPublicVariables() && bInThreadSafe;
	if(!bHasBindings && !bHasPublicVariablesToCopy)
	{
		// Nothing to do here
		return;
	}

	URigVMGraph* BindingGraph = NewObject<URigVMGraph>(EditorData, NAME_None, RF_Transient);

	FRigVMClient* VMClient = EditorData->GetRigVMClient();
	URigVMController* Controller = VMClient->GetOrCreateController(BindingGraph);

	FRigVMControllerASTLinkCheckGuard LinkCheckGuard(Controller);

	UScriptStruct* BindingsNodeType = bInThreadSafe ? FRigUnit_AnimNextExecuteBindings_WT::StaticStruct() : FRigUnit_AnimNextExecuteBindings_GT::StaticStruct();
	URigVMNode* ExecuteBindingsNode = Controller->AddUnitNode(BindingsNodeType, FRigVMStruct::ExecuteName, FVector2D::ZeroVector, FString(), false);
	if(ExecuteBindingsNode == nullptr)
	{
		InSettings.ReportError(TEXT("Could not spawn Execute Bindings node"));
		return;
	}
	URigVMPin* ExecuteBindingsExecPin = ExecuteBindingsNode->FindPin(FRigVMStruct::ExecuteContextName.ToString());
	if(ExecuteBindingsExecPin == nullptr)
	{
		InSettings.ReportError(TEXT("Could not find execute pin on Execute Bindings node"));
		return;
	}
	URigVMPin* ExecPin = ExecuteBindingsExecPin;

	// Copy public vars in the WT event
	if(bHasPublicVariablesToCopy && bInThreadSafe)
	{
		URigVMNode* CopyProxyVariablesNode = Controller->AddUnitNode(FRigUnit_CopyModuleProxyVariables::StaticStruct(), FRigVMStruct::ExecuteName, FVector2D(200, 0.0f), FString(), false);
		if(CopyProxyVariablesNode == nullptr)
		{
			InSettings.ReportError(TEXT("Could not spawn Copy System Proxy Variables node"));
			return;
		}
		URigVMPin* CopyProxyVariablesExecPin = CopyProxyVariablesNode->FindPin(FRigVMStruct::ExecuteContextName.ToString());
		if(CopyProxyVariablesExecPin == nullptr)
		{
			InSettings.ReportError(TEXT("Could not find execute pin on Copy System Proxy Variables node"));
			return;
		}
		bool bLinkAdded = Controller->AddLink(ExecuteBindingsExecPin, CopyProxyVariablesExecPin, false);
		if(!bLinkAdded)
		{
			InSettings.ReportError(TEXT("Could not link Copy System Proxy Variables node"));
			return;
		}
		ExecPin = CopyProxyVariablesExecPin;
	}

	IVariableBindingType::FBindingGraphFragmentArgs Args;
	Args.Event = BindingsNodeType;
	Args.Controller = Controller;
	Args.BindingGraph = BindingGraph;
	Args.ExecTail = ExecPin;
	Args.bThreadSafe = bInThreadSafe;

	FVector2D Location(0.0f, 0.0f);
	for(const TPair<IVariableBindingType*, TArray<IVariableBindingType::FBindingGraphInput>>& BindingGroupPair : BindingGroups)
	{
		Args.Inputs = BindingGroupPair.Value;
		BindingGroupPair.Key->BuildBindingGraphFragment(InSettings, Args, ExecPin, Location);
	}

	OutGraphs.Add(BindingGraph);
}

void FUtils::EnsureVariableIsPublic(UUAFRigVMAssetEditorData* InEditorData, FName InVariableName, bool bSetupUndoRedo)
{
	if (InEditorData == nullptr)
	{
		return;
	}

	if (IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(InEditorData->FindEntry(InVariableName)))
	{
		if (!UE::UAF::IsCrossAssetVisible(Variable->GetVariableScope()))
		{
			FCompilationScope CompileScope(LOCTEXT("ForceVariablePublicJobName", "Force Variable Public Access"), GetAsset(InEditorData));
			Variable->SetVariableScope(EUAFVariableScope::Internal, bSetupUndoRedo);
		}
	}
}

bool FUtils::HasSharedVariablesReference(const UUAFRigVMAssetEditorData* InEditorData, const UUAFSharedVariables* InSharedVariables)
{
	if (InEditorData == nullptr || InSharedVariables == nullptr)
	{
		return false;
	}

	bool bReferenced = false;
	InEditorData->ForEachEntryOfType<UUAFSharedVariablesEntry>([&bReferenced, InSharedVariables](const UUAFSharedVariablesEntry* InEntry)
	{
		if (InEntry->GetAsset() == InSharedVariables)
		{
			bReferenced = true;
			return false;
		}
		return true;
	});

	return bReferenced;
}

void FUtils::EnsureFunctionIsPublic(const FAnimNextFunctionReference& InFunction)
{
	if (InFunction.IsNone())
	{
		return;
	}

	// ResolveFunctionHeader reads the owning asset's editor data directly when it is loaded (both public and private
	// function exports), so it resolves a still-private function at bind time.
	const FRigVMGraphFunctionHeader Header = ResolveFunctionHeader(InFunction);
	if (!Header.IsValid())
	{
		return;
	}

	// MarkFunctionPublic is a public method on IRigVMClientHost (the concrete editor-data override is protected), so
	// reach it through the interface.
	UObject* HostObject = const_cast<UObject*>(Header.GetFunctionHostObject().GetObject());
	IRigVMClientHost* FunctionHost = Cast<IRigVMClientHost>(HostObject);
	if (FunctionHost == nullptr || FunctionHost->IsFunctionPublic(Header.Name))
	{
		return;
	}

	// Recompile the owning asset so it re-exports the now-public function; without this a referencing asset can't resolve
	// it until the owner is next compiled (mirrors EnsureVariableIsPublic).
	UUAFRigVMAsset* OwningAsset = nullptr;
	if (UUAFRigVMAssetEditorData* HostEditorData = Cast<UUAFRigVMAssetEditorData>(HostObject))
	{
		OwningAsset = GetAsset(HostEditorData);
	}

	if (OwningAsset != nullptr)
	{
		FCompilationScope CompileScope(LOCTEXT("ForceFunctionPublicJobName", "Force Function Public Access"), OwningAsset);
		FunctionHost->MarkFunctionPublic(Header.Name, true);
	}
	else
	{
		// No owning UAF asset (e.g. a non-UAF function host) — nothing to recompile, so just mark it public.
		FunctionHost->MarkFunctionPublic(Header.Name, true);
	}
}

bool FUtils::DoesFunctionExistInLiveLibrary(const FAnimNextFunctionReference& InFunction)
{
	// No Guid (legacy name-only reference) — nothing to match against; leave header resolution authoritative.
	const FGuid TargetGuid = InFunction.GetFunctionGuid();
	if (!TargetGuid.IsValid())
	{
		return true;
	}

	// Only a fully-loaded UAF owning asset will have a valid function library
	const UUAFRigVMAsset* OwningAsset = Cast<UUAFRigVMAsset>(InFunction.GetObject().Get());
	if (OwningAsset == nullptr || OwningAsset->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
	{
		return true;
	}

	const UUAFRigVMAssetEditorData* EditorData = GetEditorData(OwningAsset);
	const URigVMFunctionLibrary* FunctionLibrary = EditorData->GetLocalFunctionLibrary();
	if (FunctionLibrary == nullptr)
	{
		return true;
	}

	// Match by identity Guid (not name) so a renamed function isn't mistaken for a deleted one.
	return FunctionLibrary->GetFunctions().ContainsByPredicate([&TargetGuid](const URigVMLibraryNode* InFunctionNode)
	{
		return InFunctionNode != nullptr && InFunctionNode->GetFunctionIdentifier().GetGuid() == TargetGuid;
	});
}

bool FUtils::CanAddSharedVariablesReference(UUAFRigVMAssetEditorData* InEditorData, const UUAFSharedVariables* InSharedVariables, FString* OutErrorMessage)
{
	auto CheckForCircularity = [InEditorData](UUAFSharedVariables_EditorData* SourceEditorData, auto& InCheckForCircularity, TArray<const UUAFSharedVariables_EditorData*>& InOutReferenceChain)
	{
		TArray<const UUAFSharedVariables_EditorData*> ReferenceChain = InOutReferenceChain;
		ReferenceChain.Add(SourceEditorData);
		if(SourceEditorData == InEditorData)
		{
			InOutReferenceChain = ReferenceChain;
			return true;
		}

		for(UUAFRigVMAssetEntry* Entry : SourceEditorData->Entries)
		{
			if(UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry))
			{
				// SharedVariables could be nullptr as the entry is a Struct based source, or the underlying asset (UUAFSharedVariablesEntry::ObjectPath) has been deleted
				if (const UUAFSharedVariables* SharedVariables = SharedVariablesEntry->GetAsset())
				{
					UUAFSharedVariables_EditorData* EditorData = GetEditorData<UUAFSharedVariables_EditorData>(SharedVariables);
					
					if(InCheckForCircularity(EditorData, InCheckForCircularity, ReferenceChain))
					{
						InOutReferenceChain = ReferenceChain;
						return true;
					}
				}
			}
		}

		return false;
	};
	
	if (UUAFSharedVariables_EditorData* SharedVariablesEditorData = GetEditorData<UUAFSharedVariables_EditorData>(InSharedVariables))
	{
		TArray<const UUAFSharedVariables_EditorData*> EditorDataReferenceChain;
		EditorDataReferenceChain.Add(Cast<UUAFSharedVariables_EditorData>(InEditorData));
		const bool bResult = CheckForCircularity(SharedVariablesEditorData, CheckForCircularity, EditorDataReferenceChain);

		if (bResult && OutErrorMessage)
		{
			FString DependencyString;
			for (const UUAFSharedVariables_EditorData* EditorData : EditorDataReferenceChain)
			{
				if (!DependencyString.IsEmpty())
				{
					DependencyString += TEXT("\n\t");
				}
				DependencyString += GetAsset<UUAFSharedVariables>(EditorData)->GetPackage()->GetFName().ToString();
			}
			*OutErrorMessage = FString::Printf(TEXT("Failed to add Shared Variables dependency as this would introduce a circular reference:\n\t%s"), *DependencyString);
		}

		return !bResult;
	}

	return false;	
}

bool FUtils::RemoveSharedVariablesReference(UUAFRigVMAssetEditorData* InEditorData, const FSoftObjectPath& SharedVariablesPath)
{
	const FText AssetNameText = FText::FromName(InEditorData->GetTypedOuter<UUAFRigVMAsset>()->GetFName());
	if (UUAFSharedVariablesEntry* SharedVariableEntryToRemove = Cast<UUAFSharedVariablesEntry>(InEditorData->FindEntry(SharedVariablesPath.GetAssetFName())))
	{
		const FText SharedVariablesAssetNameText = FText::FromName(SharedVariablesPath.GetAssetFName());
		const FText FormattedMessage = FText::Format(LOCTEXT("RemovingSharedAssetEntryFormat", "Removing {0} from {1}"), SharedVariablesAssetNameText, AssetNameText);
		FScopedTransaction Transaction(FormattedMessage);
		
		if (const UUAFSharedVariables* SharedVariablesToRemove = SharedVariableEntryToRemove->GetAsset())
		{
			// Replace all referenced variables from the to-be-removed SharedVariables from the referencing Asset
			FAnimNextAssetRegistryExports VariableExports;
			GetExportedVariablesForAsset(SharedVariablesToRemove, VariableExports);
	
			VariableExports.ForEachExportOfType<FAnimNextVariableDeclarationData>([InEditorData, SharedVariablesPath](const FName& Identifier, const FAnimNextVariableDeclarationData& VariableDeclaration) -> bool
			{
				FAnimNextSoftVariableReference VariableReference = FAnimNextSoftVariableReference::FromName(Identifier, SharedVariablesPath);
				FAnimNextSoftVariableReference EmptyReference;
				ReplaceVariableReferences(InEditorData, VariableReference, EmptyReference);
			
				return true;
			});
		}
		else if (const UScriptStruct* Struct = SharedVariableEntryToRemove->GetStruct())
		{
			// Replace all referenced variables from the to-be-removed Native SharedVariables source from the referencing Asset
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				const FProperty* Property = *It;
				if (Property->HasAnyPropertyFlags(CPF_NativeAccessSpecifierPublic))
				{	
					FAnimNextSoftVariableReference VariableReference = FAnimNextSoftVariableReference::FromName(Property->GetFName(), SharedVariablesPath);
					FAnimNextSoftVariableReference EmptyReference;
					ReplaceVariableReferences(InEditorData, VariableReference, EmptyReference);
				}
			}
		}
	
		// Remove the entry itself
		return InEditorData->RemoveEntry(SharedVariableEntryToRemove);
	}
	
	return false;
}

FWorkspaceOutlinerItemExport FUtils::MakeFunctionExport(const URigVMLibraryNode* FunctionNode, const FWorkspaceOutlinerItemExport& ParentExport)
{
	FWorkspaceOutlinerItemExport Export;
	
	check(FunctionNode);
	if (const URigVMGraph* ContainedModelGraph = FunctionNode->GetContainedGraph())
	{
		if (const UUAFRigVMAssetEditorData* EditorData = FunctionNode->GetTypedOuter<UUAFRigVMAssetEditorData>())
		{
			if (URigVMEdGraph* EditorObject = Cast<URigVMEdGraph>(EditorData->GetEditorObjectForRigVMGraph(ContainedModelGraph)))
			{
				const FSoftObjectPath EditorObjectSoftObjPath = EditorObject;
				ensureMsgf(EditorObjectSoftObjPath.IsSubobject(), TEXT("EditorObject for RigVMFunctionReferenceNode Graph was not a subobject as expected."));

				const FName Identifier = EditorObjectSoftObjPath.IsSubobject() ? *EditorObjectSoftObjPath.GetSubPathUtf8String() : FunctionNode->GetFName();
				Export = FWorkspaceOutlinerItemExport(Identifier, ParentExport);

				Export.GetData().InitializeAsScriptStruct(FAnimNextGraphFunctionOutlinerData::StaticStruct());
				FAnimNextGraphFunctionOutlinerData& FnGraphData = Export.GetData().GetMutable<FAnimNextGraphFunctionOutlinerData>();
				FnGraphData.SoftEditorObject = EditorObject;
			}
		} 
	}
	
	return Export;
}

FWorkspaceOutlinerItemExport FUtils::MakeCollapsedGraphExport(const URigVMCollapseNode* CollapseNode, const FWorkspaceOutlinerItemExport& ParentExport)
{
	FWorkspaceOutlinerItemExport Export;
	if (CollapseNode)
	{		
		if (IRigVMClientHost* OuterHost = CollapseNode->GetImplementingOuter<IRigVMClientHost>())
		{
			if (URigVMEdGraph* EditorObject = Cast<URigVMEdGraph>(OuterHost->GetEditorObjectForRigVMGraph(CollapseNode->GetContainedGraph())))
			{
				const FSoftObjectPath EditorObjectSoftObjPath = EditorObject;
				ensureMsgf(EditorObjectSoftObjPath.IsSubobject(), TEXT("EditorObject for RigVMCollapseNode Graph was not a subobject as expected."));

				const FName Identifier = EditorObjectSoftObjPath.IsSubobject() ? *EditorObjectSoftObjPath.GetSubPathUtf8String() : CollapseNode->GetFName();
				Export = FWorkspaceOutlinerItemExport(Identifier, ParentExport);
				Export.GetData().InitializeAsScriptStruct(FAnimNextCollapseGraphOutlinerData::StaticStruct());
				FAnimNextCollapseGraphOutlinerData& FnGraphData = Export.GetData().GetMutable<FAnimNextCollapseGraphOutlinerData>();
				FnGraphData.SoftEditorObject = EditorObject;
			}
		}
	}
	
	return Export;
}

namespace Private
{
	static void AddAssetReference(const FSoftObjectPath& Path, TArray<FSoftObjectPath>& OutAssetPaths)
	{
		if (Path.IsNull() || OutAssetPaths.Contains(Path))
		{
			return;
		}

		if (const UObject* Object = Path.ResolveObject())
		{
			if (!Object->IsAsset())
			{
				return;
			}
		}
		else
		{
			FAssetData ReferencedAssetData;
			if (IAssetRegistry::GetChecked().TryGetAssetByObjectPath(Path, ReferencedAssetData) != UE::AssetRegistry::EExists::Exists)
			{
				return;
			}
		}

		OutAssetPaths.Add(Path);
	}
}

void FUtils::GetStructAssetReferences(const UScriptStruct* InStruct, const void* InStructMemory, TArray<FSoftObjectPath>& OutAssetPaths)
{
	if (InStruct == nullptr || InStructMemory == nullptr)
	{
		return;
	}

	// Visit recurses containers, nested structs and instanced structs  (visitor API has no const entry point but we are only reading)
	InStruct->Visit(const_cast<void*>(InStructMemory), [&OutAssetPaths](const FPropertyVisitorContext& Context)
	{
		const FProperty* Property = Context.Path.Top().Property;
		const void* Value = Context.Data.PropertyData;

		// special case for SoftObjectProperties to avoid FObjectPropertyBase::GetObjectPropertyValue which would load them
		if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(Property))
		{
			Private::AddAssetReference(SoftObjectProperty->GetPropertyValue(Value).ToSoftObjectPath(), OutAssetPaths);
			return EPropertyVisitorControlFlow::StepOver;
		}

		// StepOver Object properties after adding the reference (don't recurse into referenced objects)
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			Private::AddAssetReference(FSoftObjectPath(ObjectProperty->GetObjectPropertyValue(Value)), OutAssetPaths);
			return EPropertyVisitorControlFlow::StepOver;
		}

		return EPropertyVisitorControlFlow::StepInto;
	});
}

FWorkspaceOutlinerItemExport FUtils::MakeAssetReferenceExport(const FSoftObjectPath& ReferencedAssetPath, const FWorkspaceOutlinerItemExport& ParentExport, bool bShouldExpand)
{
	check(ReferencedAssetPath.IsValid());
	
	FWorkspaceOutlinerItemExport Export = FWorkspaceOutlinerItemExport(FName(ReferencedAssetPath.ToString()), ParentExport);
	Export.GetData().InitializeAs<FWorkspaceOutlinerAssetReferenceItemData>();
	FWorkspaceOutlinerAssetReferenceItemData& Data = Export.GetData().GetMutable<FWorkspaceOutlinerAssetReferenceItemData>();
	Data.ReferredObjectPath = ReferencedAssetPath;
	Data.bShouldExpandReference = bShouldExpand;
	
	return Export;
}

UUAFRigVMAsset* FUtils::GetAsset(UUAFRigVMAssetEditorData* InEditorData)
{
	check(InEditorData);
	return CastChecked<UUAFRigVMAsset>(InEditorData->GetOuter());
}

UUAFRigVMAssetEditorData* FUtils::GetEditorData(UUAFRigVMAsset* InAsset)
{
	check(InAsset);
	return CastChecked<UUAFRigVMAssetEditorData>(InAsset->EditorData);
}

const UUAFRigVMAssetEditorData* FUtils::GetEditorData(const UUAFRigVMAsset* InAsset)
{
	check(InAsset);
	return CastChecked<UUAFRigVMAssetEditorData>(InAsset->EditorData);
}

FAnimNextParamType FUtils::GetParamTypeFromPinType(const FEdGraphPinType& InPinType)
{
	FAnimNextParamType::EValueType ValueType = FAnimNextParamType::EValueType::None;
	FAnimNextParamType::EContainerType ContainerType = FAnimNextParamType::EContainerType::None;
	UObject* ValueTypeObject = nullptr;

	if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Boolean)
	{
		ValueType = FAnimNextParamType::EValueType::Bool;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Byte)
	{
		if (UEnum* Enum = Cast<UEnum>(InPinType.PinSubCategoryObject.Get()))
		{
			ValueType = FAnimNextParamType::EValueType::Enum;
			ValueTypeObject = Enum;
		}
		else
		{
			ValueType = FAnimNextParamType::EValueType::Byte;
		}
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Int)
	{
		ValueType = FAnimNextParamType::EValueType::Int32;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Int64)
	{
		ValueType = FAnimNextParamType::EValueType::Int64;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Real)
	{
		if (InPinType.PinSubCategory == UEdGraphSchema_K2::PC_Float)
		{
			ValueType = FAnimNextParamType::EValueType::Float;
		}
		else if (InPinType.PinSubCategory == UEdGraphSchema_K2::PC_Double)
		{
			ValueType = FAnimNextParamType::EValueType::Double;
		}
		else
		{
			ensure(false);	// Reals should be either floats or doubles
		}
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Float)
	{
		ValueType = FAnimNextParamType::EValueType::Float;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Double)
	{
		ValueType = FAnimNextParamType::EValueType::Double;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Name)
	{
		ValueType = FAnimNextParamType::EValueType::Name;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_String)
	{
		ValueType = FAnimNextParamType::EValueType::String;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Text)
	{
		ValueType = FAnimNextParamType::EValueType::Text;
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Enum)
	{
		ValueType = FAnimNextParamType::EValueType::Enum;
		ValueTypeObject = Cast<UEnum>(InPinType.PinSubCategoryObject.Get());
		ensure(ValueTypeObject);
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Struct)
	{
		ValueType = FAnimNextParamType::EValueType::Struct;
		ValueTypeObject = Cast<UScriptStruct>(InPinType.PinSubCategoryObject.Get());
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Object || InPinType.PinCategory == UEdGraphSchema_K2::AllObjectTypes)
	{
		ValueType = FAnimNextParamType::EValueType::Object;
		ValueTypeObject = Cast<UClass>(InPinType.PinSubCategoryObject.Get());
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_Class)
	{
		ValueType = FAnimNextParamType::EValueType::Class;
		ValueTypeObject = Cast<UClass>(InPinType.PinSubCategoryObject.Get());
		ensure(ValueTypeObject);
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_SoftObject)
	{
		ValueType = FAnimNextParamType::EValueType::SoftObject;
		ValueTypeObject = Cast<UClass>(InPinType.PinSubCategoryObject.Get());
		ensure(ValueTypeObject);
	}
	else if (InPinType.PinCategory == UEdGraphSchema_K2::PC_SoftClass)
	{
		ValueType = FAnimNextParamType::EValueType::SoftClass;
		ValueTypeObject = Cast<UClass>(InPinType.PinSubCategoryObject.Get());
		ensure(ValueTypeObject);
	}

	if(InPinType.ContainerType == EPinContainerType::Array)
	{
		ContainerType = FAnimNextParamType::EContainerType::Array;
	}
	else if(InPinType.ContainerType == EPinContainerType::Set)
	{
		ensureMsgf(false, TEXT("Set pins are not yet supported"));
	}
	if(InPinType.ContainerType == EPinContainerType::Map)
	{
		ensureMsgf(false, TEXT("Map pins are not yet supported"));
	}
	
	return FAnimNextParamType(ValueType, ContainerType, ValueTypeObject);
}

FEdGraphPinType FUtils::GetPinTypeFromParamType(const FAnimNextParamType& InParamType)
{
	FEdGraphPinType PinType;
	PinType.PinSubCategory = NAME_None;

	// Container type
	switch (InParamType.ContainerType)
	{
	case FAnimNextParamType::EContainerType::Array:
		PinType.ContainerType = EPinContainerType::Array;
		break;
	default:
		PinType.ContainerType = EPinContainerType::None;
	}

	// Value type
	switch (InParamType.ValueType)
	{
	case EPropertyBagPropertyType::Bool:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		break;
	case EPropertyBagPropertyType::Byte:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Byte;
		break;
	case EPropertyBagPropertyType::Int32:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Int;
		break;
	case EPropertyBagPropertyType::Int64:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Int64;
		break;
	case EPropertyBagPropertyType::Float:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Real;
		PinType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
		break;
	case EPropertyBagPropertyType::Double:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Real;
		PinType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
		break;
	case EPropertyBagPropertyType::Name:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Name;
		break;
	case EPropertyBagPropertyType::String:
		PinType.PinCategory = UEdGraphSchema_K2::PC_String;
		break;
	case EPropertyBagPropertyType::Text:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Text;
		break;
	case EPropertyBagPropertyType::Enum:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Enum;
		PinType.PinSubCategoryObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		if (UEnum* Enum = Cast<UEnum>(PinType.PinSubCategoryObject))
		{
			if (Enum->GetMaxEnumValue() <= (int64)std::numeric_limits<uint8>::max())
			{
				// Use byte for BP. It will use the correct picker and enum k2 node.
				PinType.PinCategory = UEdGraphSchema_K2::PC_Byte;
			}
		}
		break;
	case EPropertyBagPropertyType::Struct:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
		PinType.PinSubCategoryObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::Object:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Object;
		PinType.PinSubCategoryObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::SoftObject:
		PinType.PinCategory = UEdGraphSchema_K2::PC_SoftObject;
		PinType.PinSubCategoryObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::Class:
		PinType.PinCategory = UEdGraphSchema_K2::PC_Class;
		PinType.PinSubCategoryObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::SoftClass:
		PinType.PinCategory = UEdGraphSchema_K2::PC_SoftClass;
		PinType.PinSubCategoryObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	default:
		break;
	}

	return PinType;
}

FRigVMTemplateArgumentType FUtils::GetRigVMArgTypeFromParamType(const FAnimNextParamType& InParamType)
{
	FRigVMTemplateArgumentType ArgType;

	FString CPPTypeString;

	// Value type
	switch (InParamType.ValueType)
	{
	case EPropertyBagPropertyType::Bool:
		CPPTypeString = RigVMTypeUtils::BoolType;
		break;
	case EPropertyBagPropertyType::Byte:
		CPPTypeString = RigVMTypeUtils::UInt8Type;
		break;
	case EPropertyBagPropertyType::Int32:
		CPPTypeString = RigVMTypeUtils::UInt32Type;
		break;
	case EPropertyBagPropertyType::Int64:
		ensureMsgf(false, TEXT("Unhandled value type %d"), EnumToUnderlyingType(InParamType.ValueType));
		break;
	case EPropertyBagPropertyType::Float:
		CPPTypeString = RigVMTypeUtils::FloatType;
		break;
	case EPropertyBagPropertyType::Double:
		CPPTypeString = RigVMTypeUtils::DoubleType;
		break;
	case EPropertyBagPropertyType::Name:
		CPPTypeString = RigVMTypeUtils::FNameType;
		break;
	case EPropertyBagPropertyType::String:
		CPPTypeString = RigVMTypeUtils::FStringType;
		break;
	case EPropertyBagPropertyType::Text:
		ensureMsgf(false, TEXT("Unhandled value type %d"), EnumToUnderlyingType(InParamType.ValueType));
		break;
	case EPropertyBagPropertyType::Enum:
		CPPTypeString = RigVMTypeUtils::CPPTypeFromEnum(Cast<UEnum>(InParamType.ValueTypeObject.Get()));
		ArgType.CPPTypeObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::Struct:
		CPPTypeString = RigVMTypeUtils::GetUniqueStructTypeName(Cast<UScriptStruct>(InParamType.ValueTypeObject.Get()));
		ArgType.CPPTypeObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::Object:
		CPPTypeString = RigVMTypeUtils::CPPTypeFromObject(Cast<UClass>(InParamType.ValueTypeObject.Get()), RigVMTypeUtils::EClassArgType::AsObject);
		ArgType.CPPTypeObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::SoftObject:
		ensureMsgf(false, TEXT("Unhandled value type %d"), EnumToUnderlyingType(InParamType.ValueType));
		break;
	case EPropertyBagPropertyType::Class:
		CPPTypeString = RigVMTypeUtils::CPPTypeFromObject(Cast<UClass>(InParamType.ValueTypeObject.Get()), RigVMTypeUtils::EClassArgType::AsClass);
		ArgType.CPPTypeObject = const_cast<UObject*>(InParamType.ValueTypeObject.Get());
		break;
	case EPropertyBagPropertyType::SoftClass:
		ensureMsgf(false, TEXT("Unhandled value type %d"), EnumToUnderlyingType(InParamType.ValueType));
		break;
	default:
		ensureMsgf(false, TEXT("Unhandled value type %d"), EnumToUnderlyingType(InParamType.ValueType));
		break;
	}

	// Container type
	switch (InParamType.ContainerType)
	{
	case FAnimNextParamType::EContainerType::None:
		break;
	case FAnimNextParamType::EContainerType::Array:
		CPPTypeString = FString::Printf(RigVMTypeUtils::TArrayTemplate, *CPPTypeString);
		break;
	default:
		ensureMsgf(false, TEXT("Unhandled container type %d"), EnumToUnderlyingType(InParamType.ContainerType));
		break;
	}

	ArgType.CPPType = *CPPTypeString;

	return ArgType;
}

void FUtils::SetupEventGraph(URigVMController* InController, UScriptStruct* InEventStruct, FName InEventName, bool bPrintPythonCommand)
{
	// Clear the graph
	InController->RemoveNodes(InController->GetGraph()->GetNodes());

	if (InEventStruct->IsChildOf(FRigUnit_AnimNextUserEvent::StaticStruct()))
	{
		FRigUnit_AnimNextUserEvent Defaults;
		Defaults.Name = InEventName;
		Defaults.SortOrder = InEventName.GetNumber();
		InController->AddUnitNodeWithDefaults(InEventStruct, Defaults, FRigVMStruct::ExecuteName, FVector2D(0.0f, 0.0f), FString(), false);
	}
	else if (InEventStruct == FRigVMFunction_UserDefinedEvent::StaticStruct())
	{
		FRigVMFunction_UserDefinedEvent Defaults;
		Defaults.EventName = InEventName;
		InController->AddUnitNodeWithDefaults(InEventStruct, Defaults, FRigVMStruct::ExecuteName, FVector2D(0.0f, 0.0f), FString(), false);
	}
	else
	{
		InController->AddUnitNode(InEventStruct, FRigVMStruct::ExecuteName, FVector2D(0.0f, 0.0f), FString(), false);
	}
}

FAnimNextParamType FUtils::FindVariableType(const FAnimNextVariableReference& InVariableReference)
{
	// If this is likely a struct variable, just resolve & search for the member
	if (const UScriptStruct* Struct = Cast<UScriptStruct>(InVariableReference.GetObject()))
	{
		if (const FProperty* Property = Struct->FindPropertyByName(InVariableReference.GetName()))
		{
			return FAnimNextParamType::FromProperty(Property);
		}
	}
	else if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InVariableReference.GetObject()))
	{
		UUAFRigVMAssetEditorData* AssetEditorData = CastChecked<UUAFRigVMAssetEditorData>(Asset->EditorData);
		AssetEditorData->ConditionalPreload();
		if (const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(AssetEditorData->FindEntry(InVariableReference.GetName())))
		{
			return Variable->GetType();
		}
	}
	else if (const IRigVMRuntimeAssetInterface* RigVMAsset = Cast<IRigVMRuntimeAssetInterface>(InVariableReference.GetObject()))
	{
		if (const FProperty* Property = InVariableReference.ResolveProperty())
		{
			return FAnimNextParamType::FromProperty(Property);
		}
	}

	return FAnimNextParamType();
}


FAnimNextParamType FUtils::FindVariableType(const FAnimNextSoftVariableReference& InSoftVariableReference)
{
	// If this is likely a struct variable, just resolve & search for the member
	if (InSoftVariableReference.GetSoftObjectPath().GetLongPackageName().StartsWith(TEXT("/Script/")))
	{
		if (const UScriptStruct* Struct = Cast<UScriptStruct>(InSoftVariableReference.GetSoftObjectPath().TryLoad()))
		{
			if (const FProperty* Property = Struct->FindPropertyByName(InSoftVariableReference.GetName()))
			{
				return FAnimNextParamType::FromProperty(Property);
			}
		}
	}
	else
	{
		// Query the asset registry for the asset
		FAssetData AssetData = IAssetRegistry::GetChecked().GetAssetByObjectPath(InSoftVariableReference.GetSoftObjectPath(), IsRunningCookCommandlet());

		// If the asset is loaded, just use it
		if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(AssetData.FastGetAsset(false)))
		{
			const UUAFRigVMAssetEditorData* EditorData = GetEditorData<UUAFRigVMAssetEditorData>(Asset);
			FAnimNextAssetRegistryExports Exports;

			FAssetRegistryTagsContextData ContextData(EditorData, EAssetRegistryTagsCaller::Uncategorized);
			const FAssetRegistryTagsContext Context(ContextData);
			GetAssetVariableExports(EditorData, Exports, Context);

			for(const FAnimNextExport& Export : Exports.Exports)
			{
				const FAnimNextVariableDeclarationData* Data = Export.Data.GetPtr<FAnimNextVariableDeclarationData>();
				if(Export.Identifier == InSoftVariableReference.GetName() && Data)
				{
					return Data->Type;
				}
			}
		}
		else
		{
			// Otherwise use AR data to find its exports
			FAnimNextAssetRegistryExports Exports;
			if (GetExportedVariablesForAsset(AssetData, Exports))
			{
				for(const FAnimNextExport& Export : Exports.Exports)
				{
					if(Export.Identifier == InSoftVariableReference.GetName())
					{
						if (const FAnimNextVariableDeclarationData* VariableDeclaration = Export.Data.GetPtr<FAnimNextVariableDeclarationData>())
						{
							return VariableDeclaration->Type;
						}
					}
				}
			}
		}
	}

	return FAnimNextParamType();
}

bool FUtils::GetExportedVariablesForAsset(const FAssetData& InAsset, FAnimNextAssetRegistryExports& OutExports)
{
	return GetExportsOfTypeForAsset<FAnimNextVariableDeclarationData>(InAsset, OutExports);
}

bool FUtils::GetExportedVariablesFromAssetRegistry(TMap<FAssetData, FAnimNextAssetRegistryExports>& OutExports)
{	
	return GetExportsOfTypeFromAssetRegistry<FAnimNextVariableDeclarationData>(OutExports);
}

void FUtils::GetAssetFunctions(const UUAFRigVMAssetEditorData* InEditorData, FRigVMGraphFunctionHeaderArray& OutExports)
{
	for (const FRigVMGraphFunctionData& FunctionData : InEditorData->GraphFunctionStore.PublicFunctions)
	{
		if (FunctionData.Header.IsValid())
		{
			OutExports.Headers.Add(FunctionData.Header);
		}
	}
}

void FUtils::GetAssetPrivateFunctions(const UUAFRigVMAssetEditorData* InEditorData, FRigVMGraphFunctionHeaderArray& OutExports)
{
	for (const FRigVMGraphFunctionData& FunctionData : InEditorData->GraphFunctionStore.PrivateFunctions)
	{
		// Note: We dont check compilation data here as private functions are not compiled if they are not referenced
		OutExports.Headers.Add(FunctionData.Header);
	}
}

bool FUtils::GetExportedFunctionsFromAssetRegistry(FName Tag, TMap<FAssetData, FRigVMGraphFunctionHeaderArray>& OutExports)
{
	TArray<FAssetData> AssetData;
	{
		FARFilter Filter;
		Filter.TagsAndValues.Add(Tag);
		Filter.bIncludeOnlyOnDiskAssets = IsRunningCookCommandlet();
		IAssetRegistry::GetChecked().GetAssets(Filter, AssetData);
	}

	const FArrayProperty* HeadersProperty = CastField<FArrayProperty>(FRigVMGraphFunctionHeaderArray::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigVMGraphFunctionHeaderArray, Headers)));
	if (!HeadersProperty)
	{
		return false;
	}

	for (const FAssetData& Asset : AssetData)
	{
		const FString TagValue = Asset.GetTagValueRef<FString>(Tag);
		FRigVMGraphFunctionHeaderArray AssetExports;

		if (HeadersProperty->ImportText_Direct(*TagValue, &AssetExports, nullptr, EPropertyPortFlags::PPF_None) != nullptr)
		{
			if (AssetExports.Headers.Num() > 0)
			{
				FRigVMGraphFunctionHeaderArray& AssetArray = OutExports.FindOrAdd(Asset);
				AssetArray.Headers.Append(MoveTemp(AssetExports.Headers));
			}
		}
	}

	return OutExports.Num() > 0;
}

FRigVMGraphFunctionHeader FUtils::ResolveFunctionHeader(const FAnimNextFunctionReference& InReference)
{
	if (InReference.IsNone())
	{
		return FRigVMGraphFunctionHeader();
	}

	const FGuid& TargetGuid = InReference.GetFunctionGuid();
	const bool bHasGuid = TargetGuid.IsValid();

	// Name fallback for legacy data without a GUID.
	FName FallbackName = NAME_None;
	if (!bHasGuid)
	{
#if WITH_EDITORONLY_DATA
		FallbackName = FName(InReference.GetDisplayName());
#else
		return FRigVMGraphFunctionHeader();
#endif
	}

	auto MatchHeader = [bHasGuid, &TargetGuid, FallbackName](const FRigVMGraphFunctionHeader& Header) -> bool
	{
		if (!bHasGuid)
		{
			return Header.Name == FallbackName;
		}
		// Variant.Guid is a legacy match: references saved before FromHeader switched to the identity Guid.
		return Header.LibraryPointer.GetGuid() == TargetGuid || Header.Variant.Guid == TargetGuid;
	};

	// Asset-scoped lookup first when the reference carries its owning asset.
	if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InReference.GetObject().Get()))
	{
		FRigVMGraphFunctionHeaderArray FunctionExports;

		// Needs to be fully loaded (not the case during serialization)
		if (!Asset->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
		{
			const UUAFRigVMAssetEditorData* EditorData = GetEditorData<UUAFRigVMAssetEditorData>(Asset);
			GetAssetFunctions(EditorData, FunctionExports);
			GetAssetPrivateFunctions(EditorData, FunctionExports);
		}
		else
		{
			// Asset not fully loaded — pull both exports tags from the AR
			const FAssetData AssetData = IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(Asset), IsRunningCookCommandlet());
			if (const FArrayProperty* HeadersProperty = CastField<FArrayProperty>(FRigVMGraphFunctionHeaderArray::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigVMGraphFunctionHeaderArray, Headers))))
			{
				auto AppendFromTag = [&AssetData, HeadersProperty, &FunctionExports](FName Tag)
				{
					const FString TagValue = AssetData.GetTagValueRef<FString>(Tag);
					FRigVMGraphFunctionHeaderArray Parsed;
					if (HeadersProperty->ImportText_Direct(*TagValue, &Parsed, nullptr, EPropertyPortFlags::PPF_None) != nullptr)
					{
						FunctionExports.Headers.Append(MoveTemp(Parsed.Headers));
					}
				};
				AppendFromTag(AnimNextPublicGraphFunctionsExportsRegistryTag);
				AppendFromTag(AnimNextPrivateGraphFunctionsExportsRegistryTag);
			}
		}

		if (FRigVMGraphFunctionHeader* HeaderPtr = FunctionExports.Headers.FindByPredicate(MatchHeader))
		{
			return *HeaderPtr;
		}

		return FRigVMGraphFunctionHeader();
	}

	// Otherwise fetch data from AR (slow)
	TMap<FAssetData, FRigVMGraphFunctionHeaderArray> PublicExports;
	GetExportedFunctionsFromAssetRegistry(AnimNextPublicGraphFunctionsExportsRegistryTag, PublicExports);

	// No owning asset on the reference — walk all assets' public exports. Used for cross-context bindings (e.g. chooser tables).
	for (const TPair<FAssetData, FRigVMGraphFunctionHeaderArray>& Pair : PublicExports)
	{
		for (const FRigVMGraphFunctionHeader& Header : Pair.Value.Headers)
		{
			if (MatchHeader(Header))
			{
				return Header;
			}
		}
	}

	return FRigVMGraphFunctionHeader();
}

bool FUtils::ReStampStaleFunctionReferenceGuid(FAnimNextFunctionReference& InOutReference)
{
	if (InOutReference.IsNone())
	{
		return false;
	}

	const FRigVMGraphFunctionHeader Header = ResolveFunctionHeader(InOutReference);
	if (!Header.IsValid())
	{
		return false;
	}

	const FGuid StoredGuid = InOutReference.GetFunctionGuid();
	const FGuid IdentityGuid = Header.LibraryPointer.GetGuid();

	// Only re-stamp when the reference holds exactly the legacy variant Guid; identity/other left untouched (idempotent).
	if (!Header.Variant.Guid.IsValid() || StoredGuid != Header.Variant.Guid || StoredGuid == IdentityGuid)
	{
		return false;
	}

	InOutReference = FAnimNextFunctionReference::FromHeader(Header, InOutReference.GetObject().Get());
	return true;
}

bool FUtils::RepairFunctionReferenceByNameOnOwner(FAnimNextFunctionReference& InOutReference)
{
#if WITH_EDITORONLY_DATA
	// Only a reference that names a loaded asset and resolves to none of its functions, by identity or variant Guid.
	const UUAFRigVMAsset* Owner = Cast<UUAFRigVMAsset>(InOutReference.GetObject().Get());
	if (Owner == nullptr || Owner->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad) || !InOutReference.GetFunctionGuid().IsValid())
	{
		return false;
	}
	if (ResolveFunctionHeader(InOutReference).IsValid())
	{
		return false;
	}
	const UUAFRigVMAssetEditorData* EditorData = GetEditorData<UUAFRigVMAssetEditorData>(Owner);
	if (EditorData == nullptr)
	{
		return false;
	}
	return RepairFunctionReferenceByName(InOutReference, Owner, GetFunctionHeadersByGuid(EditorData));
#else
	return false;
#endif
}

TMap<FGuid, FRigVMGraphFunctionHeader> FUtils::GetFunctionHeadersByGuid(const UUAFRigVMAssetEditorData* InEditorData)
{
	TMap<FGuid, FRigVMGraphFunctionHeader> Headers;
	if (InEditorData == nullptr)
	{
		return Headers;
	}
	for (const TArray<FRigVMGraphFunctionData>* Functions : { &InEditorData->GraphFunctionStore.PublicFunctions, &InEditorData->GraphFunctionStore.PrivateFunctions })
	{
		for (const FRigVMGraphFunctionData& FunctionData : *Functions)
		{
			if (FunctionData.Header.IsValid())
			{
				Headers.Add(FunctionData.Header.LibraryPointer.GetGuid(), FunctionData.Header);
			}
		}
	}
	return Headers;
}

static void AddParamToSet(const FAnimNextExport& InNewParam, TSet<FAnimNextExport>& OutExports)
{
	if(FAnimNextExport* ExistingEntry = OutExports.Find(InNewParam))
	{
		const FAnimNextVariableDeclarationData* NewData = InNewParam.Data.GetPtr<FAnimNextVariableDeclarationData>();
		FAnimNextVariableDeclarationData* ExistingData = ExistingEntry->Data.GetMutablePtr<FAnimNextVariableDeclarationData>();
		check(NewData && ExistingData);
		
		if(ExistingData->Type != NewData->Type)
		{
			UE_LOGFMT(LogAnimation, Warning, "Type mismatch between parameter {ParameterName}. {ParamType1} vs {ParamType2}", InNewParam.Identifier, NewData->Type.ToString(), ExistingData->Type.ToString());
		}
		ExistingData->Flags |= NewData->Flags;
	}
	else
	{
		OutExports.Add(InNewParam);
	}
}

void FUtils::GetAssetVariableExports(const UUAFRigVMAssetEditorData* EditorData, FAnimNextAssetRegistryExports& OutExports, FAssetRegistryTagsContext Context)
{
	OutExports.Exports.Reserve(EditorData->Entries.Num());

	TSet<FAnimNextExport> ExportSet;
	GetAssetVariableExports(EditorData, ExportSet, Context);
	OutExports.Exports.Append(ExportSet.Array());
}

void FUtils::GetAssetVariableExports(const UUAFRigVMAssetEditorData* InEditorData, TSet<FAnimNextExport>& OutExports, FAssetRegistryTagsContext Context, EAnimNextExportedVariableFlags InFlags /*= EAnimNextExportedVariableFlags::NoFlags*/)
{
	for(const UUAFRigVMAssetEntry* Entry : InEditorData->Entries)
	{
		if(const UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			const bool bReferencedVariableEntry = EnumHasAnyFlags(InFlags, EAnimNextExportedVariableFlags::Referenced);
			// Only mark variable as declared when retrieving exports for the asset which actually contains it (non-recursive)
			EAnimNextExportedVariableFlags Flags = bReferencedVariableEntry ? InFlags : EAnimNextExportedVariableFlags::Declared | InFlags;
			if(UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope()))
			{
				Flags |= EAnimNextExportedVariableFlags::Public;
			}
			if(VariableEntry->GetVariableScope() == EUAFVariableScope::Input)
			{
				Flags |= EAnimNextExportedVariableFlags::Input;
			}
			else if (VariableEntry->GetVariableScope() == EUAFVariableScope::Output)
			{
				Flags |= EAnimNextExportedVariableFlags::Output;
			}

			FAnimNextExport ParameterExport = FAnimNextExport::MakeExport<FAnimNextVariableDeclarationData>(VariableEntry->GetExportName(), VariableEntry->GetExportType(), VariableEntry->GetGuid(), Flags);
			AddParamToSet(ParameterExport, OutExports);
		}
		else if(const UUAFSharedVariablesEntry* DataInterfaceEntry = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			switch(DataInterfaceEntry->Type)
			{
			case EAnimNextSharedVariablesType::Asset:
				if(const UUAFSharedVariables* SharedVariablesAsset = DataInterfaceEntry->Asset)
				{
					UUAFSharedVariables_EditorData* EditorData = GetEditorData<UUAFSharedVariables_EditorData>(SharedVariablesAsset);
					GetAssetVariableExports(EditorData, OutExports, Context, EAnimNextExportedVariableFlags::Referenced);
				}
				break;
			case EAnimNextSharedVariablesType::Struct:
				if(const UScriptStruct* Struct = DataInterfaceEntry->Struct)
				{
					GetStructVariableExports(Struct, OutExports);
				}
				break;
			}
		}
	}

	InEditorData->ForEachVariableReference([&OutExports](const UE::UAF::UncookedOnly::FUAFVariableReferenceSite& InSite)
	{
		OutExports.Add(FAnimNextExport::MakeExport<FAnimNextVariableReferenceData>(InSite.Reference.GetName(), InSite.ReferencePath, InSite.Flags));
	});
}

void FUtils::GetStructVariableExports(const UScriptStruct* Struct, TSet<FAnimNextExport>& OutExports)
{
	TSharedRef<UE::UAF::FStructDataCache> StructData = UE::UAF::FStructDataCache::GetStructInfo(Struct);
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		if(const FProperty* Property = *It)
		{
			const FName PropertyName = Property->GetFName();
			EAnimNextExportedVariableFlags Flags = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public;
			if (StructData->GetVariableScope(PropertyName) == EUAFVariableScope::Input)
			{
				Flags |= EAnimNextExportedVariableFlags::Input;
			}
			FAnimNextExport ParameterExport = FAnimNextExport::MakeExport<FAnimNextVariableDeclarationData>(PropertyName, FAnimNextParamType::FromProperty(Property), GenerateScriptStructPropertyGUID(Property), Flags, FSoftObjectPath(Struct));
			AddParamToSet(ParameterExport, OutExports);
		}
	}
}

void FUtils::GetAssetWorkspaceExports(const UUAFRigVMAssetEditorData* EditorData, FWorkspaceOutlinerItemExports& OutExports, FAssetRegistryTagsContext Context)
{
	FWorkspaceOutlinerItemExport AssetIdentifier = FWorkspaceOutlinerItemExport(EditorData->GetOuter()->GetFName(), EditorData->GetOuter());

	const int32 RootExportIndex = OutExports.Exports.Num() - 1;

	int32 SharedVariablesGroupIndex = INDEX_NONE;
	auto AddSharedVariablesGroupEntry = [&SharedVariablesGroupIndex, &OutExports, RootExportIndex]()
	{
		const FWorkspaceOutlinerItemExport& ParentExport = OutExports.Exports[RootExportIndex];
		FWorkspaceOutlinerItemExport& GroupExport = OutExports.Exports.Add_GetRef(FWorkspaceOutlinerItemExport(FName("SharedVariablesGroup"), ParentExport));
		GroupExport.GetData().InitializeAs<FWorkspaceOutlinerGroupItemData>();
		GroupExport.GetData().GetMutable<FWorkspaceOutlinerGroupItemData>().GroupName = TEXT("Shared Variables");
		GroupExport.GetData().GetMutable<FWorkspaceOutlinerGroupItemData>().GroupIcon = *FSlateIconFinder::FindIconBrushForClass(UUAFSharedVariables::StaticClass());

		SharedVariablesGroupIndex = OutExports.Exports.Num() - 1;
	};

	// Referred SharedVariables
	EditorData->ForEachEntryOfType<UUAFSharedVariablesEntry>([&OutExports, &SharedVariablesGroupIndex, AddSharedVariablesGroupEntry](const UUAFSharedVariablesEntry* SharedVariablesEntry)
	{
		if(SharedVariablesEntry)
		{
			if (SharedVariablesGroupIndex == INDEX_NONE)
			{
				AddSharedVariablesGroupEntry();
			}

			const FSoftObjectPath ObjectPath = [SharedVariablesEntry]() -> FSoftObjectPath
			{
				switch(SharedVariablesEntry->Type)
				{
				case EAnimNextSharedVariablesType::Asset:
					{
						const UUAFRigVMAsset* Asset = SharedVariablesEntry->Asset;
						return Asset;
					}
				case EAnimNextSharedVariablesType::Struct:
					{
						const UScriptStruct* Struct = SharedVariablesEntry->Struct;
						return Struct;
					}
				}
				
				return nullptr;
			}();

			if (ObjectPath.IsValid())
			{
				OutExports.Exports.Add(MakeAssetReferenceExport(ObjectPath, OutExports.Exports[SharedVariablesGroupIndex], false));
			}
		}
		return true;
	});


	int32 GraphsGroupIndex = INDEX_NONE;
	auto AddGraphsGroupEntry = [&GraphsGroupIndex, &OutExports, RootExportIndex]()
	{
		const FWorkspaceOutlinerItemExport& ParentExport = OutExports.Exports[RootExportIndex];
		FWorkspaceOutlinerItemExport& GroupExport = OutExports.Exports.Add_GetRef(FWorkspaceOutlinerItemExport(FName("GraphsGroup"), ParentExport));
		GroupExport.GetData().InitializeAs<FWorkspaceOutlinerGroupItemData>();
		GroupExport.GetData().GetMutable<FWorkspaceOutlinerGroupItemData>().GroupName = TEXT("Graphs");
		GroupExport.GetData().GetMutable<FWorkspaceOutlinerGroupItemData>().GroupIcon = *FAppStyle::GetBrush(TEXT("GraphEditor.EventGraph_24x"));

		GraphsGroupIndex = OutExports.Exports.Num() - 1;
	};

	EditorData->ForEachEntryOfType<IUAFRigVMGraphInterface>([&EditorData, &OutExports, AssetIdentifier, &Context, &GraphsGroupIndex, &AddGraphsGroupEntry](IUAFRigVMGraphInterface* GraphInterface)
	{
		UUAFRigVMAssetEntry* Entry = CastChecked<UUAFRigVMAssetEntry>(GraphInterface);		
		if (Entry->IsHiddenInOutliner())
		{
			if (URigVMEdGraph* RigVMEdGraph = GraphInterface->GetEdGraph())
			{
				GetSubGraphWorkspaceExportsRecursive(EditorData, OutExports, AssetIdentifier, INDEX_NONE, RigVMEdGraph, Context);
			}
		}
		else
		{
			if (GraphsGroupIndex == INDEX_NONE)
			{
				AddGraphsGroupEntry();
			}
			
			FWorkspaceOutlinerItemExport& Export = OutExports.Exports.Add_GetRef(FWorkspaceOutlinerItemExport(Entry->GetEntryName(), OutExports.Exports[GraphsGroupIndex]));

			Export.GetData().InitializeAsScriptStruct(FAnimNextGraphOutlinerData::StaticStruct());
			FAnimNextGraphOutlinerData& GraphData = Export.GetData().GetMutable<FAnimNextGraphOutlinerData>();
			GraphData.SoftEntryPtr = Entry;

			if (URigVMEdGraph* RigVMEdGraph = GraphInterface->GetEdGraph())
			{					
				const int32 ExportIndex = OutExports.Exports.Num() - 1;
				GetSubGraphWorkspaceExportsRecursive(EditorData, OutExports, OutExports.Exports[ExportIndex], ExportIndex, RigVMEdGraph, Context);
			}
		}
		return true;
	});	
}

void FUtils::ProcessPinAssetReferences(const URigVMPin* InPin, FWorkspaceOutlinerItemExports& OutExports, const FWorkspaceOutlinerItemExport& RootExport, int32 ParentExportIndex)
{
	auto HandleSoftObjectPath = [&ParentExportIndex, &RootExport, &OutExports](const FSoftObjectPath& InSoftObjectPath) 
	{
		// Only add export if object is loaded, or the path actually points to an asset
		FAssetData ReferenceAssetData;
		if (InSoftObjectPath.ResolveObject() || IAssetRegistry::GetChecked().TryGetAssetByObjectPath(InSoftObjectPath, ReferenceAssetData) == UE::AssetRegistry::EExists::Exists)
		{
			const FWorkspaceOutlinerItemExport& ParentExport = ParentExportIndex == INDEX_NONE ? RootExport : OutExports.Exports[ParentExportIndex];
			OutExports.Exports.Add(MakeAssetReferenceExport(InSoftObjectPath, ParentExport, true));
		}
	};
	
	if (InPin)
	{
		const UObject* TypeObject = InPin->GetCPPTypeObject();
		if (Cast<UClass>(TypeObject))
		{
			FSoftObjectPath ObjectPath(InPin->GetDefaultValue());
			if (ObjectPath.IsValid())
			{
				HandleSoftObjectPath(ObjectPath);
			}
			else
			{

				auto HandleDirectPinVariableLink = [&HandleSoftObjectPath](const IUAFRigVMVariableInterface* InVariableInterface)
				{
					FString DefaultValue;
					InVariableInterface->GetDefaultValueString(DefaultValue);
					const FSoftObjectPath ObjectPath = FSoftObjectPath(DefaultValue);

					if (ObjectPath.IsValid())
					{
						HandleSoftObjectPath(ObjectPath);
					}
				};
				
				// Check for variable nodes linked directly to this pin
				for (URigVMPin* LinkedPin : InPin->GetLinkedSourcePins())
				{
					const URigVMNode* LinkedNode = LinkedPin->GetNode();
					if (const UUAFSharedVariableNode* LinkedSharedVariableNode = Cast<UUAFSharedVariableNode>(LinkedNode))
					{
						if (LinkedSharedVariableNode->Type == EAnimNextSharedVariablesType::Asset && LinkedSharedVariableNode->Asset)
						{
							if (const UUAFRigVMAssetEditorData* EditorData = GetEditorData<const UUAFRigVMAssetEditorData, const UUAFSharedVariables>(LinkedSharedVariableNode->Asset))
							{
								if (IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(LinkedSharedVariableNode->GetVariableName())))
								{
									HandleDirectPinVariableLink(VariableInterface);
								}
							}
						}
					}
					else if (const URigVMVariableNode* LinkedVariableNode = Cast<URigVMVariableNode>(LinkedNode))
					{
						if (UUAFRigVMAssetEditorData* EditorData = InPin->GetTypedOuter<UUAFRigVMAssetEditorData>())
						{
							if (IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(LinkedVariableNode->GetVariableName())))
							{
								HandleDirectPinVariableLink(VariableInterface);
							}
						}
					}
				}

				// Check for variable nodes linked to this pin its parent pin
				if (InPin->GetParentPin())
				{
					auto HandleParentPinVariableLink = [&HandleSoftObjectPath](const IUAFRigVMVariableInterface* InVariableInterface, const URigVMPin* InPin)
					{
						const FAnimNextParamType& ParameterType = InVariableInterface->GetType();
						if (ParameterType.GetValueType() == FAnimNextParamType::EValueType::Struct && ParameterType.GetContainerType() == FAnimNextParamType::EContainerType::None)
						{
							if (const UScriptStruct* TypeStruct = Cast<UScriptStruct>(ParameterType.GetValueTypeObject()))
							{
								if (const FProperty* StructPinProperty = TypeStruct->FindPropertyByName(InPin->GetFName()))
								{
									FString DefaultValue;
									StructPinProperty->ExportTextItem_InContainer(DefaultValue, InVariableInterface->GetValuePtr(), nullptr, nullptr, 0 );
									const FSoftObjectPath ObjectPath = FSoftObjectPath(DefaultValue);
									if (ObjectPath.IsValid())
									{
										HandleSoftObjectPath(ObjectPath);
									}
								}
							}
						}
					};
					
					for (URigVMPin* LinkedPin : InPin->GetParentPin()->GetLinkedSourcePins())
					{
						const URigVMNode* LinkedNode = LinkedPin->GetNode();
						if (const UUAFSharedVariableNode* LinkedSharedVariableNode = Cast<UUAFSharedVariableNode>(LinkedNode))
						{
							if (LinkedSharedVariableNode->Type == EAnimNextSharedVariablesType::Asset && LinkedSharedVariableNode->Asset)
							{
								if (const UUAFRigVMAssetEditorData* EditorData = GetEditorData<const UUAFRigVMAssetEditorData, const UUAFSharedVariables>(LinkedSharedVariableNode->Asset))
								{
									if (IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(LinkedSharedVariableNode->GetVariableName())))
									{
										HandleParentPinVariableLink(VariableInterface, InPin);
									}
								}
							}
						}
						else if (const URigVMVariableNode* LinkedVariableNode = Cast<URigVMVariableNode>(LinkedNode))
						{
							if (UUAFRigVMAssetEditorData* EditorData = InPin->GetTypedOuter<UUAFRigVMAssetEditorData>())
							{
								if (IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(LinkedVariableNode->GetVariableName())))
								{
									HandleParentPinVariableLink(VariableInterface, InPin);
								}
							}
						}
					}
				}
			}
		}

		else if (TypeObject == FInstancedStruct::StaticStruct() && !InPin->IsArray())
		{
			// RigVM builds no sub-pins for an instanced struct, so a hierarchy held in one - an anim node descriptor
			// and its modifiers, say - is only reachable by importing the pin's value back into a struct.
			// An array pin reports its element type here, but its value is the whole array; its element sub-pins are
			// visited below instead.
			const FString PinDefaultValue = InPin->GetDefaultValue();

			FInstancedStruct PinValue;
			if (!PinDefaultValue.IsEmpty()
				&& FInstancedStruct::StaticStruct()->ImportText(*PinDefaultValue, &PinValue, nullptr, PPF_None, nullptr, FInstancedStruct::StaticStruct()->GetName()) != nullptr)
			{
				TArray<FSoftObjectPath> ReferencedAssetPaths;
				GetStructAssetReferences(PinValue.GetScriptStruct(), PinValue.GetMemory(), ReferencedAssetPaths);

				for (const FSoftObjectPath& ReferencedAssetPath : ReferencedAssetPaths)
				{
					HandleSoftObjectPath(ReferencedAssetPath);
				}
			}
		}
		else if (const UScriptStruct* PinStruct = Cast<UScriptStruct>(TypeObject);
			PinStruct != nullptr && !InPin->IsArray() && InPin->GetSubPins().IsEmpty())
		{
			// A struct pin with the HideSubPins meta data has no sub-pins to visit below, so the instanced structs
			// that it holds are only reachable by importing the pin's value back into a struct.
			const FString PinDefaultValue = InPin->GetDefaultValue();

			FInstancedStruct PinValue(PinStruct);
			if (!PinDefaultValue.IsEmpty()
				&& PinStruct->ImportText(*PinDefaultValue, PinValue.GetMutableMemory(), nullptr, PPF_None, nullptr, PinStruct->GetName()) != nullptr)
			{
				TArray<FSoftObjectPath> ReferencedAssetPaths;
				GetStructAssetReferences(PinStruct, PinValue.GetMemory(), ReferencedAssetPaths);

				for (const FSoftObjectPath& ReferencedAssetPath : ReferencedAssetPaths)
				{
					HandleSoftObjectPath(ReferencedAssetPath);
				}
			}
		}

		for (const URigVMPin* SubPin : InPin->GetSubPins())
		{
			ProcessPinAssetReferences(SubPin, OutExports, RootExport, ParentExportIndex);
		}
	}
}

void FUtils::GetSubGraphWorkspaceExportsRecursive(const UUAFRigVMAssetEditorData* EditorData, FWorkspaceOutlinerItemExports& OutExports, const FWorkspaceOutlinerItemExport& RootExport, int32 ParentExportIndex, URigVMEdGraph* RigVMEdGraph, FAssetRegistryTagsContext Context)
{
	if (RigVMEdGraph == nullptr)
	{
		return;
	}

	// Handle pin asset references (disabled during save as GetMetaData can cause StaticFindFast calls which is prohibited during save)
	if (!Context.IsSaving())
	{
		for (const TObjectPtr<class UEdGraphNode>& Node : RigVMEdGraph->Nodes)
		{
			if (URigVMEdGraphNode* RigVMEdNode = Cast<URigVMEdGraphNode>(Node))
			{
				if (URigVMTemplateNode* TemplateRigVMNode = Cast<URigVMTemplateNode>(RigVMEdNode->GetModelNode()))
				{
					if (TemplateRigVMNode->GetScriptStruct() && TemplateRigVMNode->GetScriptStruct()->IsChildOf(FRigUnit_AnimNextBase::StaticStruct()))
					{
						for (URigVMPin* ModelPin : TemplateRigVMNode->GetPins())
						{
							if (ModelPin->GetDirection() == ERigVMPinDirection::Input)
							{
								auto HandlePin = [&OutExports, &RootExport, ParentExportIndex](const URigVMPin* InPin)
								{
									if (InPin->GetMetaData(TEXT("ExportAsReference")) == TEXT("true"))
									{
										ProcessPinAssetReferences(InPin, OutExports, RootExport, ParentExportIndex);
									}										
								};
								
								HandlePin(ModelPin);
								
								for (URigVMPin* TraitPin : ModelPin->GetSubPins())
								{									
									HandlePin(TraitPin);
								}
							}
						}
					}
				}
			}
		}
	}

	// ---- Collapsed graphs ---
	for (const TObjectPtr<UEdGraph>& SubGraph : RigVMEdGraph->SubGraphs)
	{
		URigVMEdGraph* EditorObject = Cast<URigVMEdGraph>(SubGraph);
		if (IsValid(EditorObject))
		{
			if(ensure(EditorObject->GetModel()))
			{
				// Ignore aggregate nodes
				const URigVMCollapseNode* CollapseNode = ExactCast<URigVMCollapseNode>(EditorObject->GetModel()->GetOuter());
				if (CollapseNode)
				{
					const FSoftObjectPath EditorObjectSoftObjPath = EditorObject;
					ensureMsgf(EditorObjectSoftObjPath.IsSubobject(), TEXT("EditorObject for RigVMCollapseNode Graph was not a subobject as expected."));

					const FWorkspaceOutlinerItemExport& ParentExport = ParentExportIndex == INDEX_NONE ? RootExport : OutExports.Exports[ParentExportIndex];
					const FName Identifier = EditorObjectSoftObjPath.IsSubobject() ? *EditorObjectSoftObjPath.GetSubPathUtf8String() : CollapseNode->GetFName();
					FWorkspaceOutlinerItemExport& Export = OutExports.Exports.Add_GetRef(FWorkspaceOutlinerItemExport(Identifier, ParentExport));
					Export.GetData().InitializeAsScriptStruct(FAnimNextCollapseGraphOutlinerData::StaticStruct());
					FAnimNextCollapseGraphOutlinerData& FnGraphData = Export.GetData().GetMutable<FAnimNextCollapseGraphOutlinerData>();
					FnGraphData.SoftEditorObject = EditorObject;

					int32 ExportIndex = OutExports.Exports.Num() - 1;
					GetSubGraphWorkspaceExportsRecursive(EditorData, OutExports, RootExport, ExportIndex, EditorObject, Context);
				}
			}
		}
	}
}

const FText& FUtils::GetFunctionLibraryDisplayName()
{
	static const FText FunctionLibraryName = LOCTEXT("WorkspaceFunctionLibraryName", "Function Library");
	return FunctionLibraryName;
}

#if WITH_EDITOR
void FUtils::OpenProgrammaticGraphs(UUAFRigVMAssetEditorData* EditorData, const TArray<URigVMGraph*>& ProgrammaticGraphs)
{
	UUAFRigVMAsset* OwningAsset = FUtils::GetAsset(EditorData);
	UE::Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::LoadModuleChecked<UE::Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
	if(UE::Workspace::IWorkspaceEditor* WorkspaceEditor = WorkspaceEditorModule.OpenWorkspaceForObject(OwningAsset, UE::Workspace::EOpenWorkspaceMethod::Default))
	{
		TArray<UObject*> Graphs;
		for(URigVMGraph* ProgrammaticGraph : ProgrammaticGraphs)
		{
			// Some explanation needed here!
			// URigVMEdGraph caches its underlying model internally in GetModel depending on its outer if it is no attached to a RigVMClient
			// So here we rename the graph into the transient package so we dont get any notifications
			ProgrammaticGraph->Rename(nullptr, GetTransientPackage(), REN_AllowPackageLinkerMismatch | REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);

			// then create the graph (transient so it outers to the RigVMGraph)
			URigVMEdGraph* EdGraph = CastChecked<URigVMEdGraph>(EditorData->CreateEdGraph(ProgrammaticGraph, true));

			// Then cache the model
			EdGraph->GetModel();
			Graphs.Add(EdGraph);

			// Now rename into this asset again to be able to correctly create a controller (needed to view the graph and interact with it)
			ProgrammaticGraph->Rename(nullptr, EditorData, REN_AllowPackageLinkerMismatch | REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
			URigVMController* ProgrammaticController = EditorData->GetOrCreateController(ProgrammaticGraph);

			// Resend notifications to rebuild the EdGraph
			ProgrammaticController->ResendAllNotifications();
		}

		WorkspaceEditor->OpenObjects(Graphs);
	}
}
#endif // WITH_EDITOR

FString FUtils::MakeFunctionWrapperVariableName(FName InFunctionName, FName InVariableName)
{
	// We assume the function name is enough for variable name uniqueness in this graph (We don't yet desire global uniqueness).
	return InternalVariablePrefix + InFunctionName.ToString() + "_" + InVariableName.ToString();
}

FString FUtils::MakeFunctionWrapperEventName(FName InFunctionName)
{
	return UE::UAF::MakeInternalCallEventName(InFunctionName.ToString());
}

FName FUtils::MakeFunctionWrapperEventFName(FName InFunctionName)
{
	return FName(*UE::UAF::MakeInternalCallEventName(InFunctionName.ToString()));
}

void FUtils::GetVariableNames(UUAFRigVMAssetEditorData* InEditorData, TArray<FName>& OutVariableNames, bool bRecursive)
{
	for(UUAFRigVMAssetEntry* Entry : InEditorData->Entries)
	{
		if(UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			if(UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope()))
			{
				OutVariableNames.Add(Entry->GetEntryName());
			}
		}
		else if(UUAFSharedVariablesEntry* DataInterfaceEntry = Cast<UUAFSharedVariablesEntry>(Entry))
		{
			if (bRecursive && DataInterfaceEntry->GetAsset())
			{
				UUAFSharedVariables_EditorData* EditorData = GetEditorData<UUAFSharedVariables_EditorData>(DataInterfaceEntry->GetAsset());
				GetVariableNames(EditorData, OutVariableNames);
			}
		}
	}
}

FName FUtils::GetValidVariableName(UUAFRigVMAssetEditorData* InEditorData, FName InBaseName)
{
	TArray<FName> ExistingNames;
	GetVariableNames(InEditorData, ExistingNames, true);	
	return GetValidVariableName(InBaseName, ExistingNames);	
}

FName FUtils::GetValidVariableName(FName InBaseName, const TArrayView<FName> ExistingNames)
{
	auto NameExists = [&ExistingNames](FName InName)
	{
		for(FName AdditionalName : ExistingNames)
		{
			if(AdditionalName == InName)
			{
				return true;
			}
		}

		return false;
	};

	if(!NameExists(InBaseName))
	{
		// Early out - name is valid
		return InBaseName;
	}

	int32 PostFixIndex = 0;
	TStringBuilder<128> StringBuilder;
	while(true)
	{
		StringBuilder.Reset();
		InBaseName.GetDisplayNameEntry()->AppendNameToString(StringBuilder);
		StringBuilder.Appendf(TEXT("_%d"), PostFixIndex++);

		FName TestName(StringBuilder.ToString()); 
		if(!NameExists(TestName))
		{
			return TestName;
		}
	}
}

void FUtils::DeleteVariable(UAnimNextVariableEntry* VariableEntry, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (VariableEntry)
	{
		UUAFRigVMAsset* OuterRigVMAsset = VariableEntry->GetTypedOuter<UUAFRigVMAsset>();
		check(OuterRigVMAsset);
		
		FCompilationScope CompilerResults(LOCTEXT("ModifiedAssets_DeleteVariable", "Modified Assets Delete Variable"), OuterRigVMAsset);
		
		const FAnimNextVariableReference FindReference = FAnimNextVariableReference::FromName(VariableEntry->GetEntryName(), OuterRigVMAsset);

		// Replace references with None
		UUAFRigVMAssetEditorData* EditorData = GetEditorData<UUAFRigVMAssetEditorData>(OuterRigVMAsset);

		// Replace reference across project for public variables
		const bool bIsPublicVariable = UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope());
		if (bIsPublicVariable)
		{
			constexpr bool bForceLoadReferencingAssets = false;
			ReplaceVariableReferencesAcrossProject(FAnimNextSoftVariableReference(FindReference), FAnimNextSoftVariableReference(), bForceLoadReferencingAssets, bSetupUndoRedo, bPrintPythonCommands);
		}
		else
		{
			// Otherwise replace, potential, local references only 
			ReplaceVariableReferences(EditorData, FAnimNextSoftVariableReference(FindReference), FAnimNextSoftVariableReference(), bSetupUndoRedo, bPrintPythonCommands);
		}

		EditorData->RemoveEntry(VariableEntry);
	}
}

bool FUtils::RenameVariable(UAnimNextVariableEntry* VariableEntry, const FName NewName, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	// A variable named None cannot be compiled, and an empty string converts to None
	if (NewName.IsNone())
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("FUtils::RenameVariable: Invalid name supplied."));
		return false;
	}

	if (VariableEntry)
	{
		UUAFRigVMAsset* OuterRigVMAsset = VariableEntry->GetTypedOuter<UUAFRigVMAsset>();
		check(OuterRigVMAsset);

		// Two entries with the same name would make references to either of them ambiguous
		const UUAFRigVMAssetEntry* ExistingEntry = GetEditorData(OuterRigVMAsset)->FindEntry(NewName);
		if (ExistingEntry && ExistingEntry != VariableEntry)
		{
			UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("FUtils::RenameVariable: Name '%s' is already used by another entry."), *NewName.ToString()));
			return false;
		}

		FCompilationScope CompilerResults(LOCTEXT("ModifiedAssets_RenameVariable", "Modified Assets Rename Variable"), OuterRigVMAsset);
		
		const FAnimNextSoftVariableReference FindReference = FAnimNextSoftVariableReference::FromNameAndType(VariableEntry->GetEntryName(), OuterRigVMAsset, VariableEntry->GetType());
		
		// Rename variable first
		VariableEntry->SetEntryName(NewName);
		
		const FAnimNextSoftVariableReference ReplaceReference = FAnimNextSoftVariableReference::FromName(NewName, OuterRigVMAsset);
		
		// Replace reference across project for public variables
		const bool bIsPublicVariable = UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope());
		if (bIsPublicVariable)
		{
			constexpr bool bForceLoadReferencingAssets = false;
			ReplaceVariableReferencesAcrossProject(FAnimNextSoftVariableReference(FindReference), FAnimNextSoftVariableReference(ReplaceReference), bForceLoadReferencingAssets, bSetupUndoRedo, bPrintPythonCommands);
		}
		else
		{
			// Otherwise replace, potential, local references only 
			ReplaceVariableReferences(GetEditorData(OuterRigVMAsset), FAnimNextSoftVariableReference(FindReference), FAnimNextSoftVariableReference(ReplaceReference), bSetupUndoRedo, bPrintPythonCommands);
		}

		return true;
	}

	return false;
}

UAnimNextVariableEntry* FUtils::MoveVariableToAsset(UAnimNextVariableEntry* VariableEntry, UUAFRigVMAsset* NewOuter, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (VariableEntry && NewOuter)
	{
		if (UUAFRigVMAsset* CurrentOuter = VariableEntry->GetTypedOuter<UUAFRigVMAsset>())
		{
			UUAFRigVMAssetEditorData* CurrentEditorData = GetEditorData(CurrentOuter);
			UUAFRigVMAssetEditorData* NewEditorData = GetEditorData(NewOuter);

			// A scope the target cannot declare downgrades to the closest one it can
			const EUAFVariableScope SourceScope = VariableEntry->GetVariableScope();
			const EUAFVariableScope TargetScope = NewEditorData->GetClosestDeclarableVariableScope(SourceScope);

			FCompilationScope CompilerResults(LOCTEXT("ModifiedAssets_MoveVariableToAsset", "Modified Assets Move Variable"), MakeConstArrayView({ CurrentOuter, NewOuter }));

			FString DefaultValueString;
			VariableEntry->GetDefaultValueString(DefaultValueString);

			UAnimNextVariableEntry* NewEntry = NewEditorData->AddVariable(VariableEntry->GetVariableName(), VariableEntry->GetType(), DefaultValueString, bSetupUndoRedo, bPrintPythonCommands);
			check(NewEntry);

			// Set the scope before the binding; a binding is only accepted on an Input-scope variable
			NewEntry->SetVariableScope(TargetScope, bSetupUndoRedo);

			// A downgraded variable loses its binding
			if (TargetScope == SourceScope)
			{
				TInstancedStruct<FAnimNextVariableBindingData> BindingCopy = VariableEntry->Binding.BindingData;
				NewEntry->SetBinding(MoveTemp(BindingCopy));
			}

			const FAnimNextSoftVariableReference FindReference = FAnimNextSoftVariableReference::FromName(VariableEntry->GetEntryName(), CurrentOuter);
			const FAnimNextSoftVariableReference ReplaceReference = FAnimNextSoftVariableReference::FromName(VariableEntry->GetEntryName(), NewOuter);

			// Replace reference across project for public variables
			const bool bIsPublicVariable = UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope());
			if (bIsPublicVariable)
			{
				constexpr bool bForceLoadReferencingAssets = false;
				constexpr bool bForceReplace = true;
				ReplaceVariableReferencesAcrossProject(FindReference, ReplaceReference, bForceLoadReferencingAssets, bForceReplace, bSetupUndoRedo, bPrintPythonCommands);
			}
			else
			{
				// Otherwise replace, potential, local references only
				constexpr bool bForceReplace = true;
				ReplaceVariableReferences(CurrentEditorData, FindReference, ReplaceReference, bForceReplace, bSetupUndoRedo, bPrintPythonCommands);
			}

			CurrentEditorData->RemoveEntry(VariableEntry, bSetupUndoRedo, bPrintPythonCommands);
			
			return NewEntry;
		}
	}
	
	return nullptr;
}

void FUtils::SetVariableType(UAnimNextVariableEntry* VariableEntry, const FAnimNextParamType NewType, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (VariableEntry)
	{
		UUAFRigVMAsset* OuterRigVMAsset = VariableEntry->GetTypedOuter<UUAFRigVMAsset>();
		check(OuterRigVMAsset);

		FCompilationScope CompilerResults(LOCTEXT("ModifiedAssets_SetVariableType", "Modified Assets Set Variable Type"), OuterRigVMAsset);
		
		const FAnimNextSoftVariableReference OldReference = FAnimNextSoftVariableReference::FromNameAndType(VariableEntry->GetEntryName(), OuterRigVMAsset, VariableEntry->GetType());
		const FAnimNextSoftVariableReference NewReference = FAnimNextSoftVariableReference::FromNameAndType(VariableEntry->GetEntryName(), OuterRigVMAsset, NewType);
		
		// Change variable type first
		VariableEntry->SetType(NewType);

		// Replace reference across project for public variables
		const bool bIsAPublicVariable = UE::UAF::IsCrossAssetVisible(VariableEntry->GetVariableScope());
		if (bIsAPublicVariable)
		{
			constexpr bool bForceLoadReferencingAssets = false;
			ReplaceVariableReferencesAcrossProject(OldReference, NewReference, bForceLoadReferencingAssets, bSetupUndoRedo, bPrintPythonCommands);
		}
		else
		{
			// Otherwise replace, potential, local references only 
			ReplaceVariableReferences(GetEditorData(OuterRigVMAsset), OldReference, NewReference, bSetupUndoRedo, bPrintPythonCommands);
		}
	}	
}

bool FUtils::HasSharedVariableDependency(const UUAFRigVMAsset* InAsset, const UObject* InProvider)
{
	if (!InAsset || !InProvider)
	{
		return false;
	}
	if (InAsset == InProvider)
	{
		return true;
	}
	if (InAsset->EditorData == nullptr)
	{
		return false;
	}

	TSet<const UUAFRigVMAsset*> Assets;
	TSet<const UScriptStruct*> Structs;
	TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>> RigVMAssets;
	RetrieveReferencedSharedVariableSources(InAsset, Assets, Structs, RigVMAssets);
	if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InProvider))
	{
		if (Assets.Contains(Asset))
		{
			return true;
		}
	}
	if (const UScriptStruct* Struct = Cast<UScriptStruct>(InProvider))
	{
		if (Structs.Contains(Struct))
		{
			return true;
		}
	}
	for (const TScriptInterface<const IRigVMRuntimeAssetInterface>& Asset : RigVMAssets)
	{
		if (Asset.GetObject() == InProvider)
		{
			return true;
		}
	}
	return false;
}

void FUtils::EnsureSharedVariableDependency(UUAFRigVMAssetEditorData* InEditorData, const UUAFSharedVariables* InSharedVariables, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (!InEditorData || !InSharedVariables)
	{
		return;
	}

	// GetAsset asserts on a null editor data, so resolve the owning asset only after the null guard above.
	UUAFRigVMAsset* UsingAsset = GetAsset(InEditorData);
	if (InSharedVariables == UsingAsset)
	{
		return;
	}

	const bool bHasEntry = [InEditorData, InSharedVariables]() -> bool
	{
		bool bFound = false;
		InEditorData->ForEachEntryOfType<UUAFSharedVariablesEntry>([&bFound, InSharedVariables](const UUAFSharedVariablesEntry* Entry)
		{
			if (Entry->GetType() == EAnimNextSharedVariablesType::Asset && Entry->GetAsset() == InSharedVariables)
			{
				bFound = true;
				return false;
			}
			return true;
		});
		return bFound;
	}();

	if (!bHasEntry)
	{
		FString ErrorMessage;
		if (CanAddSharedVariablesReference(InEditorData, InSharedVariables, &ErrorMessage))
		{
			FCompilationScope CompilerResults(LOCTEXT("AddSharedAssetJobName", "Add Shared Asset dependency"), UsingAsset);
			InEditorData->AddSharedVariables(InSharedVariables, bSetupUndoRedo, bPrintPythonCommands);
		}
		else
		{
			FNotificationInfo Notification(FText::FromString(ErrorMessage));
			Notification.ExpireDuration = 3.0f;
			FSlateNotificationManager::Get().AddNotification(Notification);
			UE_LOGFMT(LogAnimation, Error, "{0}", ErrorMessage);
		}
	}
}

void FUtils::EnsureSharedVariableStructDependency(TNonNullPtr<UUAFRigVMAssetEditorData> InEditorData, TNonNullPtr<const UScriptStruct> InStruct, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (!HasSharedVariableDependency(GetAsset(InEditorData), InStruct))
	{
		InEditorData->AddSharedVariablesStruct(InStruct, bSetupUndoRedo, bPrintPythonCommands);
	}
}

void FUtils::SetNodeVariableReference(UUAFRigVMAssetEditorData* InEditorData, URigVMVariableNode* InNode, const FAnimNextVariableReference& InNewRef, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (!InEditorData || !InNode)
	{
		return;
	}

	const UUAFRigVMAsset* ThisAsset = GetAsset(InEditorData);
	UAnimNextControllerBase* Controller = nullptr;
	if (IRigVMClientHost* ClientHost = InNode->GetGraph()->GetImplementingOuter<IRigVMClientHost>())
	{
		Controller = Cast<UAnimNextControllerBase>(ClientHost->GetRigVMClient()->GetController(InNode->GetGraph()));
	}
	
	if (!Controller)
	{
		return;
	}

	const UUAFRigVMAsset* NewOuterAsset = Cast<UUAFRigVMAsset>(InNewRef.GetObject());

	if (UUAFSharedVariableNode* SharedVarNode = Cast<UUAFSharedVariableNode>(InNode))
	{
		if (InNewRef.IsNone())
		{
			Controller->RemoveNode(SharedVarNode, bSetupUndoRedo, bPrintPythonCommands);
		}
		else if (NewOuterAsset == ThisAsset)
		{
			Controller->ReplaceSharedVariableNodeWithVariableNode(SharedVarNode, InNewRef.GetName(), bSetupUndoRedo, bPrintPythonCommands);
		}
		else
		{
			EnsureSharedVariableDependency(InEditorData, Cast<UUAFSharedVariables>(InNewRef.GetObject()), bSetupUndoRedo, bPrintPythonCommands);
			const FRigVMTemplateArgumentType NewRigVMType = FindVariableType(InNewRef).ToRigVMTemplateArgument();
			constexpr bool bSetupOrphanPins = true;
			Controller->RefreshSharedVariableNode(SharedVarNode->GetFName(), InNewRef.GetObject().GetPath(), InNewRef.GetName(), NewRigVMType.CPPType.ToString(), NewRigVMType.CPPTypeObject.Get(), bSetupUndoRedo, bSetupOrphanPins, bPrintPythonCommands);
		}
	}
	else
	{
		const FName OldVarName = InNode->GetVariableName();
		const bool bReplacingWithNone = InNewRef.IsNone();
		const bool bDifferentSource = !bReplacingWithNone && (NewOuterAsset != ThisAsset);

		if (bReplacingWithNone)
		{
			Controller->RemoveNode(InNode, bSetupUndoRedo, bPrintPythonCommands);
		}
		else if (bDifferentSource)
		{
			EnsureSharedVariableDependency(InEditorData, Cast<UUAFSharedVariables>(InNewRef.GetObject()), bSetupUndoRedo, bPrintPythonCommands);
			Controller->ReplaceVariableNodeWithSharedVariableNode(InNode, InNewRef.GetName(), InNewRef.GetObject(), bSetupUndoRedo, bPrintPythonCommands);
		}
		else
		{
			const FGuid EffectiveGuid = UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get().GetVariableGuidByName(InNewRef.GetName(), ThisAsset);

			// Compare the node's CURRENT pin type, not the variable definition: callers change the definition before
			// calling us, so comparing against it would always match and wrongly skip the needed pin refresh.
			const FRigVMTemplateArgumentType NewRigVMType = FindVariableType(InNewRef).ToRigVMTemplateArgument();
			const URigVMPin* ValuePin = InNode->GetValuePin();
			const bool bTypeChanged = ValuePin == nullptr || ValuePin->GetCPPType() != NewRigVMType.CPPType.ToString() || ValuePin->GetCPPTypeObject() != NewRigVMType.CPPTypeObject.Get();
			if (bTypeChanged)
			{
				Controller->OnExternalVariableTypeChanged(EffectiveGuid, NewRigVMType.CPPType.ToString(), NewRigVMType.CPPTypeObject.Get(), bSetupUndoRedo);
			}
			
			if (OldVarName != InNewRef.GetName())
			{
				Controller->OnExternalVariableRenamed(EffectiveGuid, InNewRef.GetName(), bSetupUndoRedo);
			}
		}
	}
}

void FUtils::SetVariableReference(UUAFRigVMAssetEditorData* InEditorData, const FUAFVariableReferenceSite& InSite, const FAnimNextVariableReference& InNewRef, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	UObject* OwningObject = const_cast<UObject*>(InSite.OwningObject);
	if (URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(OwningObject))
	{
		SetNodeVariableReference(InEditorData, VariableNode, InNewRef, bSetupUndoRedo, bPrintPythonCommands);
	}
	else if (InEditorData)
	{
		FUAFBindingSite BindingSite;
		BindingSite.OwningObject = OwningObject;
		BindingSite.PropertyPath = InSite.ReferencePath;
		BindingSite.OwningBindable = InSite.OwningBindable;
		BindingSite.OwningOutput = InSite.OwningOutput;
		if (InSite.OwningOutput)
		{
			InEditorData->MutateOutputBindableAtSite(BindingSite, [&InNewRef](FBindableOutputBase* Output)
			{
				if (InNewRef.IsNone())
				{
					Output->ClearBinding();
				}
				else
				{
					FUAFOutputPropertyBinding Binding = Output->GetBinding() ? *Output->GetBinding() : FUAFOutputPropertyBinding();
					Binding.TargetVariable = InNewRef;
					Output->SetBinding(Binding);
				}
			}, bSetupUndoRedo);
			return;
		}
		InEditorData->MutateBindableAtSite(BindingSite, [&InNewRef](FBindableValueBase* InBindable)
		{
			if (InNewRef.IsNone())
			{
				// Variable removed: drop the binding so the bindable falls back to its constant value
				InBindable->ClearBinding();
			}
			else
			{
				FUAFPropertyBinding NewBinding = InBindable->GetBinding() ? *InBindable->GetBinding() : FUAFPropertyBinding();
				NewBinding.SourceVariable = InNewRef;
				InBindable->SetBinding(MoveTemp(NewBinding));
			}
		}, bSetupUndoRedo);
	}
}

void FUtils::ReplaceVariableReferences(UUAFRigVMAssetEditorData* InEditorData, const FAnimNextSoftVariableReference& SoftReferenceToFind, const FAnimNextSoftVariableReference& SoftReferenceToReplaceWith, bool bForceReplace /*= false*/, bool bSetupUndoRedo /*= true*/, bool bPrintPythonCommands /*= true*/)
{
	if (InEditorData == nullptr)
	{
		return;
	}

	const FAnimNextVariableReference ReferenceToFind(SoftReferenceToFind);
	if (ReferenceToFind.IsNone())
	{
		return;
	}

	const FAnimNextVariableReference ReferenceToReplaceWith(SoftReferenceToReplaceWith);
	const UObject* FindOuterObject = ReferenceToFind.GetObject();
	const bool bReplacingWithNone = ReferenceToReplaceWith.IsNone();

	const UUAFRigVMAsset* ThisAsset = GetAsset<UUAFRigVMAsset>(InEditorData);

	// A cross-asset replacement target must be reachable from the referencing asset;
	// promote a Local target so the replaced references resolve
	if (!bReplacingWithNone && ReferenceToReplaceWith.GetObject() != nullptr && ReferenceToReplaceWith.GetObject() != ThisAsset)
	{
		if (UUAFRigVMAsset* ReplaceProviderAsset = const_cast<UUAFRigVMAsset*>(Cast<UUAFRigVMAsset>(ReferenceToReplaceWith.GetObject())))
		{
			EnsureVariableIsPublic(GetEditorData(ReplaceProviderAsset), ReferenceToReplaceWith.GetName(), bSetupUndoRedo);
		}
	}

	// Two pass iteration to prevent mutation during the loop
	TArray<UE::UAF::UncookedOnly::FUAFVariableReferenceSite> MatchingSites;
	InEditorData->ForEachVariableReference(
		[InEditorData, ThisAsset, ReferenceToFind, FindOuterObject, bReplacingWithNone, bForceReplace, ReferenceToReplaceWith, &MatchingSites](const UE::UAF::UncookedOnly::FUAFVariableReferenceSite& Site)
		{
			const bool bNameMatches = Site.Reference.GetName() == ReferenceToFind.GetName();
			bool bObjectMatches = Site.Reference.GetObject() == FindOuterObject;
			const bool bInvalidReplace = !bReplacingWithNone && !bForceReplace && !ReferenceToReplaceWith.IsValid();

			// A plain (name-only) variable node reports this asset as its source, but can reference
			// another asset's variable. When a cross-asset search names a variable this asset does not
			// declare, treat the node as a match; the replace upgrades it to a fully qualified reference.
			if (bNameMatches && !bObjectMatches && !bReplacingWithNone
				&& Site.Reference.GetObject() == ThisAsset
				&& ReferenceToReplaceWith.GetObject() != nullptr
				&& ReferenceToReplaceWith.GetObject() != ThisAsset
				&& Cast<const URigVMVariableNode>(Site.OwningObject) != nullptr
				&& Cast<const UUAFSharedVariableNode>(Site.OwningObject) == nullptr
				&& InEditorData->FindEntry(ReferenceToFind.GetName()) == nullptr)
			{
				bObjectMatches = true;
			}

			if (bNameMatches && bObjectMatches && !bInvalidReplace)
			{
				MatchingSites.Add(Site);
			}
		});

	for (const UE::UAF::UncookedOnly::FUAFVariableReferenceSite& Site : MatchingSites)
	{
		SetVariableReference(InEditorData, Site, ReferenceToReplaceWith, bSetupUndoRedo, bPrintPythonCommands);
	}
}

FUAFAssetRegistryDataVersion::Type FUtils::GetAssetRegistryDataVersion(const FAssetData& InAssetData)
{
	int32 VersionInteger = 0;
	if (InAssetData.GetTagValue(UE::UAF::AssetRegistryDataVersionTag, VersionInteger))
	{
		return static_cast<FUAFAssetRegistryDataVersion::Type>(VersionInteger);
	}

	// No tag => the asset's AR data was exported before versioning existed; treat as the earliest version.
	return FUAFAssetRegistryDataVersion::BeforeCustomVersionWasAdded;
}

bool FUtils::GetAssetExportsAtVersion(const FAssetData& InAssetData, FUAFAssetRegistryDataVersion::Type InRequiredVersion, bool bLoadIfStale, FAnimNextAssetRegistryExports& OutExports)
{
	// Regenerate the full exports from a loaded asset's live editor data (always current format, reflects unsaved edits).
	auto RegenerateFromLive = [&OutExports](const UObject* InLoadedAsset) -> bool
	{
		const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InLoadedAsset);
		const UUAFRigVMAssetEditorData* EditorData = Asset ? GetEditorData(Asset) : nullptr;
		if (EditorData == nullptr)
		{
			return false;
		}

		FAssetRegistryTagsContextData ContextData(EditorData);
		GetAssetVariableExports(EditorData, OutExports, FAssetRegistryTagsContext(ContextData));
		return true;
	};

	// A loaded asset is authoritative and always current-format (cached AR tags aren't refreshed for loaded/dirty packages).
	if (InAssetData.IsAssetLoaded() && RegenerateFromLive(InAssetData.FastGetAsset(false)))
	{
		return true;
	}

	// Unloaded but the cached exports already meet the required version - trust them without loading.
	if (GetAssetRegistryDataVersion(InAssetData) >= InRequiredVersion)
	{
		const FString TagValue = InAssetData.GetTagValueRef<FString>(UE::UAF::ExportsAnimNextAssetRegistryTag);
		return FAnimNextAssetRegistryExports::StaticStruct()->ImportText(*TagValue, &OutExports, nullptr, PPF_None, nullptr, FAnimNextAssetRegistryExports::StaticStruct()->GetName()) != nullptr;
	}

	// Unloaded and below the required version - force-load and regenerate live, if the caller allows it.
	if (bLoadIfStale && RegenerateFromLive(InAssetData.GetAsset()))
	{
		return true;
	}

	// Couldn't meet the required version (out of date, and not permitted / unable to load).
	return false;
}

void FUtils::ReplaceVariableReferencesAcrossProject(const FAnimNextSoftVariableReference& ReferenceToFind, const FAnimNextSoftVariableReference& ReferenceToReplaceWith,  bool bForceLoadAssets, bool bForceReplace /*= false*/, bool bSetupUndoRedo, bool bPrintPythonCommands)
{
	if (ReferenceToFind.IsNone())
	{
		return;
	}

	FARFilter AssetFilter;
	AssetFilter.ClassPaths = { UUAFRigVMAsset::StaticClass()->GetClassPathName() };
	AssetFilter.bRecursiveClasses = true;

	// [TODO] would this miss out assets
	//AssetFilter.TagsAndValues.Add(UE::UAF::ExportsAnimNextAssetRegistryTag, TOptional<FString>());

	TArray<FAssetData> AssetDatas;
	FModuleManager::GetModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssets(AssetFilter, AssetDatas);

	// Bindable-era exports miss only migrated write bindings, so they still match most references without a load.
	const FUAFAssetRegistryDataVersion::Type RequiredVersion = bForceLoadAssets
		? FUAFAssetRegistryDataVersion::VariableReferenceExportsIncludeOutputBindings
		: FUAFAssetRegistryDataVersion::VariableReferenceExportsIncludeBindables;

	TArray<UUAFRigVMAssetEditorData*> EditorDataRequiringReplacing;
	TArray<FSoftObjectPath> SkippedAssets;
	for (const FAssetData& AssetData : AssetDatas)
	{
		// Fetch reference exports at the required format version - force-loading out-of-date assets when permitted so
		// their (bindable) references aren't under-reported. Returns false only when out of date and we can't load.
		FAnimNextAssetRegistryExports AnimNextExports;
		if (!GetExportsOfTypeForAssetAtVersion<FAnimNextVariableReferenceData>(AssetData, RequiredVersion, bForceLoadAssets, AnimNextExports))
		{
			SkippedAssets.Add(AssetData.GetSoftObjectPath());
			continue;
		}

		bool bReferencesVariable = false;
		for (const FAnimNextExport& Export : AnimNextExports.Exports)
		{
			if (ReferenceToFind.GetName() == Export.Identifier)
			{
				bReferencesVariable = true;
				break;
			}
		}

		if (!bReferencesVariable)
		{
			// A stale unloaded asset can still hold a write-binding reference.
			if (!AssetData.IsAssetLoaded() && GetAssetRegistryDataVersion(AssetData) < FUAFAssetRegistryDataVersion::VariableReferenceExportsIncludeOutputBindings)
			{
				SkippedAssets.Add(AssetData.GetSoftObjectPath());
			}
			continue;
		}

		// Confirmed to reference the variable with current-format data; load (may already be loaded) to replace live.
		if (AssetData.IsAssetLoaded() || (bForceLoadAssets && AssetData.GetAsset()))
		{
			if (UUAFRigVMAsset* RigVMAsset = Cast<UUAFRigVMAsset>(AssetData.GetAsset()))
			{
				if (UUAFRigVMAssetEditorData* EditorData = GetEditorData(RigVMAsset))
				{
					EditorDataRequiringReplacing.Add(EditorData);
				}
			}
		}
		else
		{
			SkippedAssets.Add(AssetData.GetSoftObjectPath());
		}
	}

	if (!SkippedAssets.IsEmpty())
	{
		constexpr int32 MaxListedAssets = 5;
		TStringBuilder<512> ListedAssets;
		for (int32 AssetIndex = 0; AssetIndex < FMath::Min(SkippedAssets.Num(), MaxListedAssets); ++AssetIndex)
		{
			ListedAssets << (AssetIndex > 0 ? TEXT(", ") : TEXT("")) << SkippedAssets[AssetIndex].ToString();
		}
		if (SkippedAssets.Num() > MaxListedAssets)
		{
			ListedAssets << TEXT(", ...");
		}
		UE_LOGFMT(LogAnimation, Warning, "ReplaceVariableReferencesAcrossProject: {Count} assets were not loaded, so references they hold or may hold to '{Variable}' were not replaced. Load and resave them: {Assets}",
			("Count", SkippedAssets.Num()), ("Variable", ReferenceToFind.GetName().ToString()), ("Assets", ListedAssets.ToString()));

		FNotificationInfo Notification(FText::Format(LOCTEXT("UnloadedAssetsNotReplaced", "{0} assets were not loaded and may still reference '{1}'. Load and resave them. See the Output Log for the list."), SkippedAssets.Num(), FText::FromName(ReferenceToFind.GetName())));
		Notification.ExpireDuration = 5.0f;
		FSlateNotificationManager::Get().AddNotification(Notification);
	}

	for (UUAFRigVMAssetEditorData* EditorData : EditorDataRequiringReplacing)
	{
		ReplaceVariableReferences(EditorData, ReferenceToFind, ReferenceToReplaceWith, bForceReplace, bSetupUndoRedo, bPrintPythonCommands);
	}
}

FGuid FUtils::GenerateScriptStructPropertyGUID(const FProperty* Property)
{
	checkf(Property, TEXT("Expected valid property for GUID generation"));
	checkf(Property->GetOwnerChecked<UStruct>(), TEXT("Expected valid owning UStruct for GUID generation"));
	return UE::UAF::FStructDataCache::MakeVariableGuid(Property);
}

FAnimNextVariableReference FUtils::ParseVariableReferenceFromPin(const UEdGraphPin* InPin)
{
	FAnimNextVariableReference VariableReference;

	if (InPin)
	{
		FAnimNextVariableReference::StaticStruct()->ImportText(*InPin->DefaultValue, &VariableReference, nullptr, PPF_None, nullptr, FAnimNextVariableReference::StaticStruct()->GetName());
	}

	return VariableReference;
}

bool FUtils::TryUpgradeLegacyVariableReferencePin(UEdGraphNode* InNode, FName InVariablePinName)
{
	if (InNode == nullptr)
	{
		return false;
	}

	// Reconstruction leaves two pins with this name: the live pin and the legacy orphan
	UEdGraphPin* LivePin = nullptr;
	UEdGraphPin* LegacyPin = nullptr;
	for (UEdGraphPin* Pin : InNode->Pins)
	{
		if (Pin == nullptr || Pin->GetFName() != InVariablePinName || Pin->Direction != EGPD_Input)
		{
			continue;
		}
		(Pin->bOrphanedPin ? LegacyPin : LivePin) = Pin;
	}

	if (LivePin == nullptr || LegacyPin == nullptr)
	{
		return false;
	}

	// A live pin that already carries a reference is authored state - leave it
	if (!ParseVariableReferenceFromPin(LivePin).IsNone() || ParseVariableReferenceFromPin(LegacyPin).IsNone())
	{
		return false;
	}

	InNode->Modify();
	LivePin->Modify();
	LivePin->DefaultValue = LegacyPin->DefaultValue;
	LegacyPin->BreakAllPinLinks();
	InNode->RemovePin(LegacyPin);
	return true;
}

bool FUtils::IsPinLinkedIncludingSubPins(const UEdGraphPin* InPin)
{
	if (InPin == nullptr)
	{
		return false;
	}
	if (InPin->LinkedTo.Num() > 0)
	{
		return true;
	}
	for (const UEdGraphPin* SubPin : InPin->SubPins)
	{
		if (IsPinLinkedIncludingSubPins(SubPin))
		{
			return true;
		}
	}
	return false;
}

void FUtils::SetPinTypeRecombiningSplitPins(UEdGraphPin* InPin, const FEdGraphPinType& InNewType)
{
	if (InPin->SubPins.Num() > 0)
	{
		InPin->GetSchema()->RecombinePin(InPin->SubPins[0]);
	}
	InPin->BreakAllPinLinks();
	InPin->PinType = InNewType;
}

bool FUtils::IsInputScopeVariable(const FAnimNextVariableReference& InReference)
{
	if (const UScriptStruct* ProviderStruct = Cast<UScriptStruct>(InReference.GetObject()))
	{
		return IsNativeInputVariablesStruct(ProviderStruct);
	}

	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InReference.GetObject());
	if (ProviderAsset == nullptr)
	{
		return true;
	}

	const UUAFRigVMAssetEditorData* ProviderEditorData = GetEditorData<const UUAFRigVMAssetEditorData>(ProviderAsset);
	if (ProviderEditorData == nullptr)
	{
		return true;
	}

	const IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(ProviderEditorData->FindEntry(InReference.GetName()));
	if (VariableInterface == nullptr)
	{
		return true;
	}

	return VariableInterface->GetVariableScope() == EUAFVariableScope::Input;
}


bool FUtils::IsOutputScopeVariable(const FAnimNextVariableReference& InReference)
{
	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InReference.GetObject());
	if (ProviderAsset == nullptr)
	{
		return true;
	}

	const UUAFRigVMAssetEditorData* ProviderEditorData = GetEditorData<const UUAFRigVMAssetEditorData>(ProviderAsset);
	if (ProviderEditorData == nullptr)
	{
		return true;
	}

	const IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(ProviderEditorData->FindEntry(InReference.GetName()));
	if (VariableInterface == nullptr)
	{
		return true;
	}

	return VariableInterface->GetVariableScope() == EUAFVariableScope::Output;
}

void FUtils::PreloadVariableReferenceAssets(const UEdGraphPin* InVariablePin)
{
	const FAnimNextVariableReference VariableReference = ParseVariableReferenceFromPin(InVariablePin);
	if (!VariableReference.IsNone() && VariableReference.GetObject())
	{
		if (UObject* Object = const_cast<UObject*>(VariableReference.GetObject().Get()))
		{
			Object->ConditionalPreload();
		}
	}
}

URigVMEdGraphNode* FUtils::FindEdNodeForModelNode(const URigVMNode* InModelNode)
{
	if (InModelNode)
    {    
	    if (IRigVMClientHost* ClientHost = InModelNode->GetImplementingOuter<IRigVMClientHost>())
	    {
		    if (URigVMEdGraph* EdGraph = Cast<URigVMEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(InModelNode->GetGraph())))
		    {
			    return Cast<URigVMEdGraphNode>(EdGraph->FindNodeForModelNodeName(InModelNode->GetFName()));
		    }
	    }
    }

	return nullptr;
}

}

#undef LOCTEXT_NAMESPACE
