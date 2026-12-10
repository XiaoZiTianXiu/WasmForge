// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterScriptTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "ClusterConfiguration/DisplayClusterConfiguratorClusterUtils.h"
#include "Components/ActorComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Base.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterTestsModule.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/Transactor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

namespace DisplayClusterScriptTestUtils
{
	UDisplayClusterBlueprint* CreateTestConfigAsset(int32 NumNodes, int32 ViewportsPerNode)
	{
		static int32 AssetCounter = 0;
		UDisplayClusterBlueprint* Blueprint = DisplayClusterTestUtils::CreateDisplayClusterAsset(FString::Printf(TEXT("ScriptTestConfig_%d"), ++AssetCounter));
		if (Blueprint == nullptr)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "CreateTestConfigAsset: failed to create the asset");
			return nullptr;
		}

		UDisplayClusterConfigurationData* Config = Blueprint->GetOrLoadConfig();
		if (Config == nullptr || Config->Cluster == nullptr)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "CreateTestConfigAsset: the new asset has no cluster");
			return Blueprint;
		}

		int32 ViewportCounter = 0;
		for (int32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
		{
			const FString NodeId = FString::Printf(TEXT("Node_%d"), NodeIndex);
			UDisplayClusterConfigurationClusterNode* Node = DisplayClusterTestUtils::AddClusterNodeToCluster(Blueprint, Config->Cluster, NodeId, false);
			if (Node == nullptr)
			{
				UE_LOGF(LogDisplayClusterTests, Error, "CreateTestConfigAsset: failed to add node %ls", *NodeId);
				continue;
			}

			if (NodeIndex == 0)
			{
				UE::DisplayClusterConfiguratorClusterUtils::SetClusterNodeAsPrimary(Node);
			}

			for (int32 ViewportIndex = 0; ViewportIndex < ViewportsPerNode; ++ViewportIndex)
			{
				const FString ViewportId = FString::Printf(TEXT("VP_%d"), ViewportCounter++);
				if (DisplayClusterTestUtils::AddViewportToClusterNode(Blueprint, Node, ViewportId, false) == nullptr)
				{
					UE_LOGF(LogDisplayClusterTests, Error, "CreateTestConfigAsset: failed to add viewport %ls", *ViewportId);
				}
			}
		}

		// Re-run construction scripts of any placed instance, as the editor does after an edit
		FBlueprintEditorUtils::PostEditChangeBlueprintActors(Blueprint);

		return Blueprint;
	}

	ADisplayClusterRootActor* PlaceTestStage(UWorld* World, UDisplayClusterBlueprint* Blueprint)
	{
		if (World == nullptr || Blueprint == nullptr || Blueprint->GetGeneratedClass() == nullptr)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "PlaceTestStage: null world, asset or generated class");
			return nullptr;
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transactional;
		return World->SpawnActor<ADisplayClusterRootActor>(Blueprint->GetGeneratedClass(), SpawnParams);
	}

	FScriptCallParams::FScriptCallParams(UObject* InTarget, FName InFunctionName)
		: Target(InTarget)
		, Function(InTarget ? InTarget->FindFunction(InFunctionName) : nullptr)
		, Params(Function)
	{
		if (Function == nullptr)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "FScriptCallParams: %ls has no function %ls", *GetNameSafe(InTarget), *InFunctionName.ToString());
		}
	}

	void* FScriptCallParams::FindParam(FName ParamName, int32 ExpectedSize)
	{
		const FProperty* Param = Function ? Function->FindPropertyByName(ParamName) : nullptr;
		if (Param == nullptr || Param->GetElementSize() != ExpectedSize || Params.GetStructMemory() == nullptr)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "FScriptCallParams: %ls has no parameter %ls of the requested type", *GetNameSafe(Function), *ParamName.ToString());
			return nullptr;
		}

		return Param->ContainerPtrToValuePtr<void>(Params.GetStructMemory());
	}

	bool CallAndCaptureScriptError(UObject* Target, FName FunctionName, void* Params, FString& OutError)
	{
		OutError.Reset();

		UFunction* Function = Target ? Target->FindFunction(FunctionName) : nullptr;
		if (Function == nullptr)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "CallAndCaptureScriptError: %ls has no function %ls", *GetNameSafe(Target), *FunctionName.ToString());
			return false;
		}

		if (Params == nullptr && Function->ParmsSize > 0)
		{
			UE_LOGF(LogDisplayClusterTests, Error, "CallAndCaptureScriptError: %ls needs a parameter block", *FunctionName.ToString());
			return false;
		}

		bool bRaised = false;
		const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&bRaised, &OutError](const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
			{
				const EBlueprintExceptionType::Type Type = Info.GetType();
				const bool bIsDebuggerEvent = Type == EBlueprintExceptionType::Breakpoint
					|| Type == EBlueprintExceptionType::Tracepoint
					|| Type == EBlueprintExceptionType::WireTracepoint;
				if (!bRaised && !bIsDebuggerEvent)
				{
					bRaised = true;
					OutError = Info.GetDescription().ToString();
				}
			});

		// FBlueprintCoreDelegates::ThrowScriptException prints every raise as a LogScript warning, which automation
		// would report as a test error. The raise is the expected outcome here.
		const ELogVerbosity::Type PreviousVerbosity = LogScript.GetVerbosity();
		LogScript.SetVerbosity(ELogVerbosity::Error);
		{
			// Lets actor functions run in editor worlds, as Python's calls do
			FEditorScriptExecutionGuard ScriptGuard;
			Target->ProcessEvent(Function, Params);
		}
		LogScript.SetVerbosity(PreviousVerbosity);

		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		return bRaised;
	}

	bool CallAndCaptureScriptError(FScriptCallParams& InOutParams, FString& OutError)
	{
		if (InOutParams.GetFunction() == nullptr)
		{
			OutError.Reset();
			UE_LOGF(LogDisplayClusterTests, Error, "CallAndCaptureScriptError: no function to call");
			return false;
		}

		return CallAndCaptureScriptError(InOutParams.GetTarget(), InOutParams.GetFunction()->GetFName(), InOutParams.GetData(), OutError);
	}

	int32 GetNumUndoableTransactions()
	{
		if (GEditor == nullptr || GEditor->Trans == nullptr)
		{
			return 0;
		}

		return GEditor->Trans->GetQueueLength() - GEditor->Trans->GetUndoCount();
	}

	void ExpectUndoRedo(FAutomationTestBase& Test, TFunction<void()> Mutate, TFunction<void()> CheckBefore, TFunction<void()> CheckAfter)
	{
		if (GEditor == nullptr || GEditor->Trans == nullptr)
		{
			Test.AddError(TEXT("ExpectUndoRedo needs the editor's transaction buffer"));
			return;
		}

		// An empty transaction is discarded, so the sentinel records a throwaway object
		UDisplayClusterConfigurationHostDisplayData* Sentinel = NewObject<UDisplayClusterConfigurationHostDisplayData>(GetTransientPackage(), NAME_None, RF_Transactional);
		if (Sentinel == nullptr)
		{
			Test.AddError(TEXT("ExpectUndoRedo couldn't create its sentinel object"));
			return;
		}

		{
			FScopedTransaction SentinelTransaction(NSLOCTEXT("DisplayClusterScriptTestUtils", "SentinelTransaction", "Script test sentinel"));
			Sentinel->Modify();
		}

		const int32 NumBefore = GetNumUndoableTransactions();
		if (Mutate)
		{
			Mutate();
		}

		const int32 NumNew = GetNumUndoableTransactions() - NumBefore;
		if (!Test.TestEqual(TEXT("The change recorded exactly one undo transaction"), NumNew, 1))
		{
			return;
		}

		if (CheckAfter)
		{
			CheckAfter();
		}

		Test.TestTrue(TEXT("Undo succeeded"), GEditor->UndoTransaction());
		if (CheckBefore)
		{
			CheckBefore();
		}

		Test.TestTrue(TEXT("Redo succeeded"), GEditor->RedoTransaction());
		if (CheckAfter)
		{
			CheckAfter();
		}
	}

	bool LastTransactionContainsNonTemplateConfigObject(UObject* Expected)
	{
		if (Expected == nullptr || Expected->IsTemplate() || GEditor == nullptr || GEditor->Trans == nullptr)
		{
			return false;
		}

		const bool bIsReplicatedType = Expected->IsA<UDisplayClusterConfigurationData_Base>()
			|| Expected->IsA<AActor>()
			|| Expected->IsA<UActorComponent>();
		if (!bIsReplicatedType)
		{
			return false;
		}

		const int32 LastIndex = GetNumUndoableTransactions() - 1;
		if (LastIndex < 0)
		{
			return false;
		}

		const FTransaction* Transaction = GEditor->Trans->GetTransaction(LastIndex);
		return Transaction != nullptr && Transaction->ContainsObject(Expected);
	}

	void ResetTransactions()
	{
		if (GEditor != nullptr)
		{
			GEditor->ResetTransaction(NSLOCTEXT("DisplayClusterScriptTestUtils", "ResetTransactions", "nDisplay script test cleanup"));
		}
	}

	bool EvaluatePython(const FString& Expression, FString& OutResult, bool& bOutPythonAvailable)
	{
		OutResult.Reset();
		bOutPythonAvailable = false;

		// Runs through the "py" console command and a result file, so the tests don't depend on the PythonScriptPlugin
		// plugin. The command is deferred (and no file written) while Python isn't initialized.
		if (GEngine == nullptr || !FModuleManager::Get().IsModuleLoaded(TEXT("PythonScriptPlugin")))
		{
			return false;
		}

		const FString ResultFile = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("DisplayClusterScriptTest"), TEXT(".txt")));
		FString PythonPath = ResultFile;
		PythonPath.ReplaceInline(TEXT("\\"), TEXT("/"));

		const FString Command = FString::Printf(TEXT("py open(r'%s', 'w').write(repr(%s))"), *PythonPath, *Expression);
		if (!GEngine->Exec(nullptr, *Command))
		{
			return false;
		}

		bOutPythonAvailable = FFileHelper::LoadFileToString(OutResult, *ResultFile);
		IFileManager::Get().Delete(*ResultFile, false, false, true);
		return bOutPythonAvailable;
	}
}

#endif
