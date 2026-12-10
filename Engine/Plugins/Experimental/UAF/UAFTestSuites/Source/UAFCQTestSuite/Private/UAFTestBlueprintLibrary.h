// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "IAnimNextRigVMGraphInterface.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextRigVMFunctionData.h"
#include "AutomationTestModule.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "Templates/NonNullPointer.h"
#include "UncookedOnlyUtils.h"
#include "Component/AnimNextComponent.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Factories/Factory.h"
#include "Misc/AutomationTest.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/UAFSystemAssetData.h"
#include "Tests/EnsureScope.h"
#include "UObject/Class.h"
#include "UAFTestBlueprintLibrary.generated.h"

UCLASS()
class UUAFTestBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
	
public:

	// Overrides a.UAF.AnimGraph.HideTraitNodes and returns the tag to pass to PopHideTraitNodesOverride.
	// Python tests pop the override when done, which restores the previous value and priority.
	UFUNCTION(BlueprintCallable, Category = "UAF|Test")
	static FName PushHideTraitNodesOverride(bool bInHideTraitNodes)
	{
		return UE::UAF::UncookedOnly::PushHideTraitNodesOverride(bInHideTraitNodes);
	}

	// Removes an override that PushHideTraitNodesOverride returned.
	UFUNCTION(BlueprintCallable, Category = "UAF|Test")
	static void PopHideTraitNodesOverride(FName InOverrideTag)
	{
		UE::UAF::UncookedOnly::PopHideTraitNodesOverride(InOverrideTag);
	}
		
	UFUNCTION(BlueprintCallable, Category="UAFTest", meta=(ScriptMethod))
	static void ExecuteVM(UUAFSystem* InModule, const FName& InEventName, bool& bExecutionResult, TArray<FString>& OutMessages)
	{
		bExecutionResult = false;
		
		if (InModule == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "Invalid Asset in UUAFTestBlueprintLibrary::ExecuteVM")
			return;
		}
	
		if (!InModule->SupportsEvent(InEventName))
		{
			UE_LOGF(LogAnimation, Warning, "%ls does not support event named %ls", *InModule->GetName(), *InEventName.ToString());
			return;
		}
	
		if (InModule->GetVM() == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "%ls does not contain a valid VM", *InModule->GetName());
			return;
		}
	
		if (UUAFSystem_EditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFSystem_EditorData>(InModule))
		{
			if (EditorData->bVMRecompilationRequired)
			{
				UE_LOGF(LogAnimation, Warning, "%ls requires compilation - so invoking now", *InModule->GetName());
				EditorData->RecompileVM();
			}
		
			if (InModule->CompilationState == EAnimNextRigVMAssetState::CompiledWithErrors)
			{
				UE_LOGF(LogAnimation, Warning, "%ls compilation finished with errors", *InModule->GetName());
				return;
			}
		}
	
		FRigVMRuntimeSettings RuntimeSettings;
		RuntimeSettings.SetLogFunction([&OutMessages, ModuleName = InModule->GetName()](const FRigVMLogSettings& InLogSettings, const FRigVMExecuteContext* InContext, const FString& Message)
		{
			OutMessages.Add(Message);
		});
		InModule->GetRigVMExtendedExecuteContext().SetRuntimeSettings(RuntimeSettings);

		ERigVMExecuteResult Result = InModule->GetVM()->ExecuteVM(InModule->GetRigVMExtendedExecuteContext(), InEventName);
	
		InModule->GetRigVMExtendedExecuteContext().SetRuntimeSettings(FRigVMRuntimeSettings());

		bExecutionResult = Result == ERigVMExecuteResult::Succeeded;
	}
	
	UFUNCTION(BlueprintCallable, Category="UAFTest")
	static UUAFRigVMAsset* CreateAsset(TSubclassOf<UFactory> InAssetFactoryClass, const FName& InName)
	{
		if(InAssetFactoryClass.Get() == nullptr)
        {
			UE_LOGF(LogAnimation, Warning, "Invalid InAssetFactoryClass in UUAFTestBlueprintLibrary::CreateAsset");
			return nullptr;
		}

		UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), InAssetFactoryClass.Get());
		if(Factory == nullptr)
        {
			UE_LOGF(LogAnimation, Warning, "Failed to create Factory of class %ls", *InAssetFactoryClass.Get()->GetName());
			return nullptr;
        }
		
		if (!Factory->GetSupportedClass()->IsChildOf(UUAFRigVMAsset::StaticClass()))
		{
			UE_LOGF(LogAnimation, Warning, "Factory %ls provided to UUAFTestBlueprintLibrary::CreateAsset does not support a UUAFRigVMAsset-based asset", *InAssetFactoryClass.Get()->GetName());
			return nullptr;
		}
		
		UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(Factory->FactoryCreateNew(Factory->GetSupportedClass(), GetTransientPackage(), InName, RF_Transient, nullptr, nullptr, NAME_None));
		
		return Asset;
	}
	
	// Test helper: mark a function as public so it gets compiled into FunctionData
	static void MarkFunctionAsPublic(UUAFRigVMAsset* InAsset, FName InFunctionName)
	{
		if (InAsset)
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
			FRigVMGraphFunctionData* FuncData = EditorData->GraphFunctionStore.FindFunctionByName(InFunctionName);
			if (FuncData)
			{
				EditorData->GraphFunctionStore.MarkFunctionAsPublic(FuncData->Header.LibraryPointer, true);
			}
		}
	}

	// Test helper: mark a function as private so the wrap-everything path drives its dispatch
	static void MarkFunctionAsPrivate(UUAFRigVMAsset* InAsset, FName InFunctionName)
	{
		if (InAsset)
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
			FRigVMGraphFunctionData* FuncData = EditorData->GraphFunctionStore.FindFunctionByName(InFunctionName);
			if (FuncData)
			{
				EditorData->GraphFunctionStore.MarkFunctionAsPublic(FuncData->Header.LibraryPointer, false);
			}
		}
	}

	// Test helper: run the load-time stale function reference fixup (normally invoked from HandlePackageDone)
	static void ReStampStaleFunctionReferencesOnLoad(UUAFRigVMAsset* InAsset)
	{
		if (InAsset)
		{
			UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset)->ReStampStaleFunctionReferencesOnLoad();
		}
	}

	// Test helper: run the load-time legacy bindable text fixup (normally invoked from HandlePackageDone)
	static void UpgradeLegacyBindableTextOnLoad(TNonNullPtr<UUAFRigVMAsset> InAsset)
	{
		UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset.Get())->UpgradeLegacyBindableTextOnLoad();
	}

	// Test helper: get the FunctionGuid from a function's compiled FunctionData
	static FGuid GetFunctionGuid(const UUAFRigVMAsset* InAsset, FName InFunctionName)
	{
		if (InAsset)
		{
			const FName EventName = UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(InFunctionName);
			for (const FAnimNextRigVMFunctionData& Data : InAsset->FunctionData)
			{
				if (Data.EventName == EventName)
				{
					return Data.FunctionGuid;
				}
			}
		}
		return FGuid();
	}

	// Test helper: assigns a System to a UAF component, mirroring what the asset wizard does when it authors an actor Blueprint.
	UFUNCTION(BlueprintCallable, Category="UAFTest")
	static bool SetUAFSystem(UUAFComponent* InComponent, UUAFSystem* InSystem)
	{
		if (InComponent == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "Invalid InComponent in UUAFTestBlueprintLibrary::SetUAFSystem")
			return false;
		}

		if (InSystem == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "Invalid InSystem in UUAFTestBlueprintLibrary::SetUAFSystem")
			return false;
		}

		if (InComponent->IsRegistered())
		{
			UE_LOGF(LogAnimation, Warning, "UUAFTestBlueprintLibrary::SetUAFSystem requires an unregistered component - %ls is already registered", *InComponent->GetPathName())
			return false;
		}

		TInstancedStruct<FUAFSystemFactoryAsset> AssetData;
		AssetData.InitializeAs<FUAFSystemFactoryAsset_System>(InSystem);
		InComponent->SetAsset(MoveTemp(AssetData));

		return true;
	}

	// Test helper: reads back the System assigned to a UAF component, so tests can assert the binding survived Blueprint compilation
	UFUNCTION(BlueprintPure, Category="UAFTest")
	static const UUAFSystem* GetUAFSystem(const UUAFComponent* InComponent)
	{
		if (InComponent == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "Invalid InComponent in UUAFTestBlueprintLibrary::GetUAFSystem")
			return nullptr;
		}

		const TConstStructView<FUAFSystemFactoryAsset> AssetData = InComponent->GetAssetData();
		if (AssetData.IsValid() && AssetData.GetScriptStruct()->IsChildOf<FUAFSystemFactoryAsset_System>())
		{
			return AssetData.Get<FUAFSystemFactoryAsset_System>().System.Get();
		}

		return nullptr;
	}

	// Test helper: every entry of a UAF RigVM asset (the editor data's entry list is not public)
	static TArray<UUAFRigVMAssetEntry*> GetEntries(UUAFRigVMAsset* InAsset)
	{
		TArray<UUAFRigVMAssetEntry*> Result;
		UUAFRigVMAssetEditorData* EditorData = InAsset ? UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset) : nullptr;
		if (EditorData == nullptr)
		{
			return Result;
		}
		const FArrayProperty* EntriesProperty = FindFProperty<FArrayProperty>(EditorData->GetClass(), TEXT("Entries"));
		const FObjectPropertyBase* InnerProperty = EntriesProperty ? CastField<FObjectPropertyBase>(EntriesProperty->Inner) : nullptr;
		if (InnerProperty == nullptr)
		{
			return Result;
		}
		FScriptArrayHelper Helper(EntriesProperty, EntriesProperty->ContainerPtrToValuePtr<void>(EditorData));
		for (int32 Index = 0; Index < Helper.Num(); ++Index)
		{
			Result.Add(Cast<UUAFRigVMAssetEntry>(InnerProperty->GetObjectPropertyValue(Helper.GetRawPtr(Index))));
		}
		return Result;
	}

	// Test helper: path name of the Shared Variables asset referenced by every shared-variables entry of the asset ("None" for a null entry)
	static TArray<FString> GetSharedVariablesEntryPaths(UUAFRigVMAsset* InAsset)
	{
		TArray<FString> Paths;
		for (const UUAFRigVMAssetEntry* Entry : GetEntries(InAsset))
		{
			if (const UUAFSharedVariablesEntry* SharedEntry = Cast<UUAFSharedVariablesEntry>(Entry))
			{
				// The entry's asset accessor is not public
				const FObjectPropertyBase* AssetProperty = FindFProperty<FObjectPropertyBase>(SharedEntry->GetClass(), TEXT("Asset"));
				const UObject* Shared = AssetProperty ? AssetProperty->GetObjectPropertyValue_InContainer(SharedEntry) : nullptr;
				Paths.Add(Shared ? Shared->GetPathName() : FString(TEXT("None")));
			}
		}
		return Paths;
	}

	// Test helper: The first time a UAF System workspace opens, SUAFVerseAssetPanel
	// hits an ensure in VerseClassTypeAdapterDetails.cpp (ViewedType != nullptr) once per session. Not UAF core, so until the running test
	// ends a game-thread ensure handler swallows that one ensure before FDebug::EnsureFailed logs anything. Any other ensure is reported as
	// usual and fails the test. No log patterns are needed.
	static bool IgnoreVerseTypeAdapterEnsure()
	{
		FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
		if (Framework.GetCurrentTest() == nullptr || !IsInGameThread())
		{
			return false;
		}
		// The ensure handler is thread_local; the panel is built on the game thread
		static TUniquePtr<FEnsureScope> VerseEnsureScope;
		static FDelegateHandle TestEndHandle;
		if (!VerseEnsureScope.IsValid())
		{
			VerseEnsureScope = MakeUnique<FEnsureScope>([](const FEnsureHandlerArgs& InArgs)
			{
				return InArgs.Expression != nullptr && FCStringAnsi::Strstr(InArgs.Expression, "ViewedType != nullptr") != nullptr;
			});
			TestEndHandle = Framework.OnTestEndEvent.AddLambda([](FAutomationTestBase*)
			{
				VerseEnsureScope.Reset();
				// Last statement: removing the binding destroys this (capture-less) lambda
				FAutomationTestFramework::Get().OnTestEndEvent.Remove(TestEndHandle);
			});
		}
		return true;
	}
	// Simulates an entry whose graph creation was undone, for graphless-entry regression tests.
	UFUNCTION(BlueprintCallable, Category = "UAF|Test")
	static bool RemoveGraphKeepingEntry(UUAFRigVMAsset* InAsset, URigVMGraph* InGraph)
	{
		if (InAsset == nullptr || InGraph == nullptr)
		{
			return false;
		}
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
		UUAFRigVMAssetEntry* Entry = EditorData->FindEntryForRigVMGraph(InGraph);
		IUAFRigVMGraphInterface* GraphInterface = Cast<IUAFRigVMGraphInterface>(Entry);
		if (GraphInterface == nullptr || !EditorData->RemoveEdGraph(InGraph))
		{
			return false;
		}
		const bool bRemoved = EditorData->RemoveModel(InGraph->GetNodePath(), false, false);
		return bRemoved && EditorData->FindEntry(Entry->GetEntryName()) == Entry
			&& GraphInterface->GetRigVMGraph() == nullptr && GraphInterface->GetEdGraph() == nullptr;
	}

};
