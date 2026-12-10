// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMEditorBlueprintLibrary.h"
#include "RigVMDeveloperModule.h"
#include "RigVMEditorAsset.h"
#include "RigVMPythonUtils.h"
#include "RigVMPythonUtilsInternal.h"
#include "RigVMRuntimeAsset.h"
#include "RigVMModel/RigVMController.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/CoreMisc.h"
#include "Misc/ScopedSlowTask.h"
#include "UObject/UObjectIterator.h"
#include "ImageUtils.h"
#include "TextureResource.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/WidgetRenderer.h"
#include "RenderingThread.h"
#include "Misc/FileHelper.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "RigVMCore/RigVMScriptErrors.h"
#include "Editor/RigVMMinimalEnvironment.h"
#include "Widgets/SRigVMGraphNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMEditorBlueprintLibrary)

#define LOCTEXT_NAMESPACE "RigVMEditorBlueprintLibrary"

namespace UE::RigVMEditor::Private
{
	/** Raises a script error that names InFunctionName and InFilterName as unbound, or fires an ensure without a script frame. */
	void RaiseUnboundFilterError(const TCHAR* InFunctionName, const TCHAR* InFilterName)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(
			TEXT("%s: The %s is unbound. Bind a function to it."),
			InFunctionName,
			InFilterName));
	}

	/** Returns a native filter that executes InAssetDataFilter. InAssetDataFilter must be bound. */
	FRigVMAssetDataFilter MakeAssetDataFilter(const FRigVMAssetDataFilterDynamic& InAssetDataFilter)
	{
		return FRigVMAssetDataFilter::CreateLambda(
			[InAssetDataFilter](const FAssetData& AssetData) -> bool
			{
				return InAssetDataFilter.Execute(AssetData);
			});
	}

	/** Returns a native filter that executes InBlueprintFilter. InBlueprintFilter must be bound. */
	FRigVMBlueprintFilter MakeBlueprintFilter(const FRigVMBlueprintFilterDynamic& InBlueprintFilter)
	{
		return FRigVMBlueprintFilter::CreateLambda(
			[InBlueprintFilter](
				const URigVMBlueprint* Blueprint,
				const TArray<FRigVMBlueprintLoadLogEntry>& LogEntries) -> bool
			{
				return InBlueprintFilter.Execute(Blueprint, LogEntries);
			});
	}

	/** Returns a native filter that executes InNodeFilter. InNodeFilter must be bound. */
	FRigVMNodeFilter MakeNodeFilter(const FRigVMNodeFilterDynamic& InNodeFilter)
	{
		return FRigVMNodeFilter::CreateLambda(
			[InNodeFilter](const URigVMBlueprint* Blueprint, const URigVMNode* Node) -> bool
			{
				return InNodeFilter.Execute(Blueprint, Node);
			});
	}

	/**
	 * Records the script messages that the filters it executes raise, and passes them to the active script exception handler on destruction.
	 * Stops executing filters after a filter raised a script error, so a filter loop ends at the first error.
	 */
	class FScopedFilterScriptMessages
	{
	public:
		FScopedFilterScriptMessages() = default;
		~FScopedFilterScriptMessages();

		FScopedFilterScriptMessages(const FScopedFilterScriptMessages&) = delete;
		FScopedFilterScriptMessages& operator=(const FScopedFilterScriptMessages&) = delete;
		FScopedFilterScriptMessages(FScopedFilterScriptMessages&&) = delete;
		FScopedFilterScriptMessages& operator=(FScopedFilterScriptMessages&&) = delete;

		/** Returns true if a filter raised a script error. */
		bool HasError() const
		{
			return bHasError;
		}

		/** Executes InFilter with InArgs. Returns false when InFilter raises a script error, and without executing InFilter after an error. */
		template<typename FilterType, typename... ArgTypes>
		bool Execute(const FilterType& InFilter, ArgTypes&&... InArgs)
		{
			if (bHasError)
			{
				return false;
			}

			const auto RecordFilterMessage = [this](
				ELogVerbosity::Type InVerbosity,
				const TCHAR* InMessage,
				const TCHAR* InStackMessage)
			{
				RecordMessage(InVerbosity, InMessage, InStackMessage);
			};
			FScopedScriptExceptionHandler ScriptExceptionHandler(RecordFilterMessage);
			const bool bFilterPassed = InFilter.Execute(Forward<ArgTypes>(InArgs)...);

			return bFilterPassed && !bHasError;
		}

	private:
		struct FScriptMessage
		{
			ELogVerbosity::Type Verbosity = ELogVerbosity::Error;
			FString Message;
			FString StackMessage;
		};

		void RecordMessage(
			ELogVerbosity::Type InVerbosity,
			const TCHAR* InMessage,
			const TCHAR* InStackMessage);

		/** The script messages in the order the filters raised them */
		TArray<FScriptMessage> ScriptMessages;

		bool bHasError = false;
	};

	FScopedFilterScriptMessages::~FScopedFilterScriptMessages()
	{
		for (const FScriptMessage& ScriptMessage : ScriptMessages)
		{
			FScriptExceptionHandler::Get().HandleException(
				ScriptMessage.Verbosity,
				*ScriptMessage.Message,
				*ScriptMessage.StackMessage);
		}
	}

	void FScopedFilterScriptMessages::RecordMessage(
		ELogVerbosity::Type InVerbosity,
		const TCHAR* InMessage,
		const TCHAR* InStackMessage)
	{
		FScriptMessage& ScriptMessage = ScriptMessages.AddDefaulted_GetRef();
		ScriptMessage.Verbosity = InVerbosity;
		ScriptMessage.Message = InMessage ? InMessage : TEXT("");
		ScriptMessage.StackMessage = InStackMessage ? InStackMessage : TEXT("");

		const bool bIsError = InVerbosity == ELogVerbosity::Error || InVerbosity == ELogVerbosity::Fatal;
		if (bIsError)
		{
			bHasError = true;
		}
	}

	/**
	 * Returns the assets of InClass that InAssetDataFilter passes, or every asset of InClass while InAssetDataFilter is unbound.
	 *
	 * Stops filtering at the first script error InAssetDataFilter raises, and returns the assets it passed before the error.
	 */
	TArray<FAssetData> GetAssetsWithFilter(
		UClass* InClass,
		const FRigVMAssetDataFilter& InAssetDataFilter,
		FScopedFilterScriptMessages& OutFilterScriptMessages)
	{
		FARFilter Filter;
		if(InClass == nullptr)
		{
			for (TObjectIterator<UClass> It; It; ++It)
			{
				UClass* Class = *It;

				// Skip abstract and non-blueprintable classes if needed
				if (Class->HasAnyClassFlags(CLASS_Abstract))
				{
					continue;
				}

				if (Class->ImplementsInterface(URigVMEditorAssetInterface::StaticClass()))
				{
					Filter.ClassPaths.Add(Class->GetClassPathName());
				}
				else if (Class->ImplementsInterface(URigVMRuntimeAssetInterface::StaticClass()))
				{
					Filter.ClassPaths.Add(Class->GetClassPathName());
				}
				else if (Class->IsChildOf(URigVMBlueprintGeneratedClass::StaticClass()))
				{
					Filter.ClassPaths.Add(Class->GetClassPathName());
				}
			}
		}
		else
		{
			if (!InClass->IsChildOf(URigVMBlueprint::StaticClass()) &&
				!InClass->IsChildOf(URigVMBlueprintGeneratedClass::StaticClass()))
			{
				return TArray<FAssetData>();
			}

			Filter.ClassPaths.Add(InClass->GetClassPathName());
		}


		const FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));

		// Collect a full list of assets with the specified class
		TArray<FAssetData> AssetDataList;
		AssetRegistryModule.Get().GetAssets(Filter, AssetDataList);

		if(InAssetDataFilter.IsBound())
		{
			TArray<FAssetData> FilteredAssetDataList;
			for(const FAssetData& AssetData : AssetDataList)
			{
				if(OutFilterScriptMessages.Execute(InAssetDataFilter, AssetData))
				{
					FilteredAssetDataList.Add(AssetData);
				}
				else if (OutFilterScriptMessages.HasError())
				{
					break;
				}
			}
			Swap(FilteredAssetDataList, AssetDataList);
		}

		return AssetDataList;
	}
}

void URigVMEditorBlueprintLibrary::RecompileVM(URigVMBlueprint* InBlueprint)
{
	if(InBlueprint == nullptr)
	{
		return;
	}
	InBlueprint->RecompileVM();
}

void URigVMEditorBlueprintLibrary::RecompileVMIfRequired(URigVMBlueprint* InBlueprint)
{
	if(InBlueprint == nullptr)
	{
		return;
	}
	InBlueprint->RecompileVMIfRequired();
}

void URigVMEditorBlueprintLibrary::RequestAutoVMRecompilation(URigVMBlueprint* InBlueprint)
{
	if(InBlueprint == nullptr)
	{
		return;
	}
	InBlueprint->RequestAutoVMRecompilation();
}

namespace UE::RigVMEditor::Private
{
	IRigVMEditorAssetInterface* FindEditorAsset(UObject* InAsset)
	{
		// A Blueprint Independent rig from the Content Browser or an asset picker is the runtime asset, and a Blueprint rig
		// can arrive as its generated class; in both cases the graph lives in the editor asset.
		if (IRigVMRuntimeAssetInterface* RuntimeAsset = Cast<IRigVMRuntimeAssetInterface>(InAsset))
		{
			return Cast<IRigVMEditorAssetInterface>(RuntimeAsset->GetEditorOnlyData());
		}
		return Cast<IRigVMEditorAssetInterface>(InAsset);
	}
}

URigVMGraph* URigVMEditorBlueprintLibrary::GetModel(UObject* InBlueprint)
{
	if (const IRigVMEditorAssetInterface* EditorAsset = UE::RigVMEditor::Private::FindEditorAsset(InBlueprint))
	{
		return EditorAsset->GetDefaultModel();
	}
	return nullptr;
}

URigVMController* URigVMEditorBlueprintLibrary::GetController(UObject* InBlueprint)
{
	if (const IRigVMEditorAssetInterface* EditorAsset = UE::RigVMEditor::Private::FindEditorAsset(InBlueprint))
	{
		return EditorAsset->GetController();
	}
	return nullptr;
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssets()
{
	return LoadAssetsByClass(URigVMBlueprint::StaticClass());
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsByClass(TSubclassOf<URigVMBlueprint> InClass)
{
	return LoadAssetsWithAssetDataAndBlueprintFilters(InClass, FRigVMAssetDataFilter(), FRigVMBlueprintFilter());
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithBlueprintFilter_ForBlueprint(
	TSubclassOf<URigVMBlueprint> InClass, FRigVMBlueprintFilterDynamic InBlueprintFilter)
{
	if (!InBlueprintFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithBlueprintFilter"),
			TEXT("blueprint filter"));
		return TArray<URigVMBlueprint*>();
	}

	return LoadAssetsWithAssetDataAndBlueprintFilters(
		InClass,
		FRigVMAssetDataFilter(),
		UE::RigVMEditor::Private::MakeBlueprintFilter(InBlueprintFilter));
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithAssetDataFilter_ForBlueprint(
	TSubclassOf<URigVMBlueprint> InClass, FRigVMAssetDataFilterDynamic InAssetDataFilter)
{
	if (!InAssetDataFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithAssetDataFilter"),
			TEXT("asset data filter"));
		return TArray<URigVMBlueprint*>();
	}

	return LoadAssetsWithAssetDataAndBlueprintFilters(
		InClass,
		UE::RigVMEditor::Private::MakeAssetDataFilter(InAssetDataFilter),
		FRigVMBlueprintFilter());
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithNodeFilter_ForBlueprint(
	TSubclassOf<URigVMBlueprint> InClass, FRigVMNodeFilterDynamic InNodeFilter)
{
	if (!InNodeFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithNodeFilter"),
			TEXT("node filter"));
		return TArray<URigVMBlueprint*>();
	}

	return LoadAssetsWithNodeFilter(
		InClass,
		UE::RigVMEditor::Private::MakeNodeFilter(InNodeFilter));
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithNodeFilter(
	TSubclassOf<URigVMBlueprint> InClass,
	FRigVMNodeFilter InNodeFilter)
{
	return LoadAssetsWithAssetDataAndNodeFilters(InClass, FRigVMAssetDataFilter(), InNodeFilter);
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithAssetDataAndBlueprintFilters_ForBlueprint(
	TSubclassOf<URigVMBlueprint> InClass,
	FRigVMAssetDataFilterDynamic InAssetDataFilter,
	FRigVMBlueprintFilterDynamic InBlueprintFilter)
{
	if (!InAssetDataFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithAssetDataAndBlueprintFilters"),
			TEXT("asset data filter"));
		return TArray<URigVMBlueprint*>();
	}

	if (!InBlueprintFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithAssetDataAndBlueprintFilters"),
			TEXT("blueprint filter"));
		return TArray<URigVMBlueprint*>();
	}

	return LoadAssetsWithAssetDataAndBlueprintFilters(
		InClass,
		UE::RigVMEditor::Private::MakeAssetDataFilter(InAssetDataFilter),
		UE::RigVMEditor::Private::MakeBlueprintFilter(InBlueprintFilter));
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithAssetDataAndBlueprintFilters(
	TSubclassOf<URigVMBlueprint> InClass, 
	FRigVMAssetDataFilter InAssetDataFilter, 
	FRigVMBlueprintFilter InBlueprintFilter
)
{
	UE::RigVMEditor::Private::FScopedFilterScriptMessages FilterScriptMessages;
	TArray<FAssetData> AssetDataList = UE::RigVMEditor::Private::GetAssetsWithFilter(InClass, InAssetDataFilter, FilterScriptMessages);

	const int32 NumAssets = AssetDataList.Num();

	TArray<URigVMBlueprint*> LoadedAssets;
	{
		const FString Title = FString::Printf(TEXT("Load all %s assets..."), *InClass->GetName()); 
		FScopedSlowTask LoadAssetsTask(static_cast<float>(NumAssets), FText::FromString(Title));
		LoadAssetsTask.MakeDialog(true);

		for(int32 Index = 0; Index < NumAssets; Index++)
		{
			const bool bShouldStop = LoadAssetsTask.ShouldCancel() || FilterScriptMessages.HasError();
			if (bShouldStop)
			{
				break;
			}

			const FAssetData& AssetData = AssetDataList[Index];
			LoadAssetsTask.EnterProgressFrame(1, FText::FromName(AssetData.PackageName));		

			static constexpr ANSICHAR Format[] = "[%d/%d]: %ls -> %ls";
			UE_LOGF(LogRigVM, Display, Format, Index, NumAssets, *AssetData.AssetName.ToString(), *AssetData.PackageName.ToString())

			// completely ignore exceptions during this scope
			FScopedScriptExceptionHandler ScopedScriptExceptionHandler([](ELogVerbosity::Type Verbosity, const TCHAR* ErrorMessage, const TCHAR* StackMessage)
			{
				FString Message;
				if(ErrorMessage)
				{
					Message += ErrorMessage;
				}
				if(StackMessage)
				{
					if(!Message.IsEmpty())
					{
						Message += TEXT("\n");
					}
					Message += StackMessage;
				}

				if(Verbosity == ELogVerbosity::Error || Verbosity == ELogVerbosity::Fatal)
				{
					UE_LOGF(LogRigVMDeveloper, Error, "%ls", *Message);
				}
				else if(Verbosity == ELogVerbosity::Warning)
				{
					UE_LOGF(LogRigVMDeveloper, Warning, "%ls", *Message);
				}
				else
				{
					UE_LOGF(LogRigVMDeveloper, Display, "%ls", *Message);
				}
			});

			// set up a lambda to record all error messages
			TArray<FRigVMBlueprintLoadLogEntry> LogEntries;

			if(InBlueprintFilter.IsBound())
			{
				URigVMBlueprint::QueueCompilerMessageDelegate(FOnRigVMReportCompilerMessage::FDelegate::CreateLambda(
					[&LogEntries](EMessageSeverity::Type InSeverity, UObject* InSubject, const FString& InMessage)
					{
						ERigVMBlueprintLoadLogSeverity Severity = ERigVMBlueprintLoadLogSeverity::Display;
						if(InSeverity == EMessageSeverity::Warning)
						{
							Severity = ERigVMBlueprintLoadLogSeverity::Warning;
						}
						else if(InSeverity == EMessageSeverity::Error)
						{
							Severity = ERigVMBlueprintLoadLogSeverity::Error;
						}
						LogEntries.Emplace(Severity, InSubject, InMessage);
					})
				);
			}
			
			if(URigVMBlueprint* Blueprint = Cast<URigVMBlueprint>(AssetData.GetAsset()))
			{
				if(InBlueprintFilter.IsBound())
				{
					if(FilterScriptMessages.Execute(InBlueprintFilter, Blueprint, LogEntries))
					{
						LoadedAssets.Add(Blueprint);
					}
				}
				else
				{
					LoadedAssets.Add(Blueprint);
				}

				Blueprint->OnReportCompilerMessage().Clear();
			}

			if(InBlueprintFilter.IsBound())
			{
				URigVMBlueprint::ClearQueuedCompilerMessageDelegates();
			}
			LoadAssetsTask.ForceRefresh();
		}
	}

	return LoadedAssets;
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithAssetDataAndNodeFilters_ForBlueprint(
	TSubclassOf<URigVMBlueprint> InClass, FRigVMAssetDataFilterDynamic InAssetDataFilter,
	FRigVMNodeFilterDynamic InNodeFilter)
{
	if (!InAssetDataFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithAssetDataAndNodeFilters"),
			TEXT("asset data filter"));
		return TArray<URigVMBlueprint*>();
	}

	if (!InNodeFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("LoadAssetsWithAssetDataAndNodeFilters"),
			TEXT("node filter"));
		return TArray<URigVMBlueprint*>();
	}

	return LoadAssetsWithAssetDataAndNodeFilters(
		InClass,
		UE::RigVMEditor::Private::MakeAssetDataFilter(InAssetDataFilter),
		UE::RigVMEditor::Private::MakeNodeFilter(InNodeFilter));
}

TArray<URigVMBlueprint*> URigVMEditorBlueprintLibrary::LoadAssetsWithAssetDataAndNodeFilters(
	TSubclassOf<URigVMBlueprint> InClass, FRigVMAssetDataFilter InAssetDataFilter, FRigVMNodeFilter InNodeFilter)
{
	// When InNodeFilter is unbound, pass an unbound blueprint filter, so every loaded blueprint is kept
	if (!InNodeFilter.IsBound())
	{
		return LoadAssetsWithAssetDataAndBlueprintFilters(
			InClass,
			InAssetDataFilter,
			FRigVMBlueprintFilter());
	}

	return LoadAssetsWithAssetDataAndBlueprintFilters(InClass, InAssetDataFilter, FRigVMBlueprintFilter::CreateLambda(
		[InNodeFilter](const URigVMBlueprint* Blueprint, const TArray<FRigVMBlueprintLoadLogEntry>& LogEntries) -> bool
		{
			TArray<URigVMGraph*> Models = Blueprint->GetAllModels();
			int32 NumNodes = 0;
			for(const URigVMGraph* Model : Models)
			{
				NumNodes += Model->GetNodes().Num();
			}
			UE::RigVMEditor::Private::FScopedFilterScriptMessages NodeFilterScriptMessages;
			FScopedSlowTask FilterNodesTask(static_cast<float>(NumNodes), LOCTEXT("FilteringNodes", "Filtering Nodes"));
			for(const URigVMGraph* Model : Models)
			{
				for(const URigVMNode* Node : Model->GetNodes())
				{
					FilterNodesTask.EnterProgressFrame(1);		
					if(NodeFilterScriptMessages.Execute(InNodeFilter, Blueprint, Node))
					{
						return true;
					}
					if (NodeFilterScriptMessages.HasError())
					{
						return false;
					}
				}
			}
			return false;
		})
	);
}

TArray<FAssetData> URigVMEditorBlueprintLibrary::GetAssetsWithFilter_ForBlueprint(
	TSubclassOf<URigVMBlueprint> InClass, FRigVMAssetDataFilterDynamic InAssetDataFilter)
{
	if (!InAssetDataFilter.IsBound())
	{
		UE::RigVMEditor::Private::RaiseUnboundFilterError(
			TEXT("GetAssetsWithFilter"),
			TEXT("asset data filter"));
		return TArray<FAssetData>();
	}

	return GetAssetsWithFilter(
		InClass,
		UE::RigVMEditor::Private::MakeAssetDataFilter(InAssetDataFilter));
}

TArray<FAssetData> URigVMEditorBlueprintLibrary::GetAssetsWithFilter(
		UClass* InClass,
		FRigVMAssetDataFilter InAssetDataFilter)
{
	UE::RigVMEditor::Private::FScopedFilterScriptMessages FilterScriptMessages;
	return UE::RigVMEditor::Private::GetAssetsWithFilter(InClass, InAssetDataFilter, FilterScriptMessages);
}

TArray<FString> URigVMEditorBlueprintLibrary::GeneratePythonCommandsFromAsset(UObject* InAsset, const FString& InNewPackagePath)
{
	// Use the editor asset of a runtime asset, so both asset types generate the same script
	IRigVMEditorAssetInterface* EditorAsset = UE::RigVMEditor::Private::FindEditorAsset(InAsset);
	if (!EditorAsset)
	{
		const FString ErrorMessage = InAsset ?
			FString::Printf(TEXT("GeneratePythonCommandsFromAsset: '%s' is neither an editor asset nor a runtime asset that holds one."), *InAsset->GetPathName()) :
			FString(TEXT("GeneratePythonCommandsFromAsset: the asset is null."));
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(ErrorMessage);

		return TArray<FString>();
	}
	const UObject* EditorAssetObject = EditorAsset->GetObject();

	static constexpr TCHAR AutoVMRecompileVariableName[] = TEXT("auto_vm_recompile");
	static constexpr TCHAR VariablesBeforeScriptVariableName[] = TEXT("variables_before_script");
	static constexpr TCHAR RestoreVariablesFunctionName[] = TEXT("restore_variables_before_script");
	static constexpr TCHAR ScriptVariablesExpression[] = TEXT("(lambda: None).__builtins__['locals']()");
	const TCHAR* AssetVariableName = RigVMPythonUtils::ScriptVariableNames::Asset;
	const UClass* AssetClass = EditorAssetObject->GetClass();
	const FString SetAutoVMRecompilePythonName = UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED_FROM_CLASS(AssetClass, IRigVMEditorAssetInterface, SetAutoVMRecompile);

	constexpr bool bCreateAsset = true;
	const TArray<FString> ContextCommands = EditorAsset->GeneratePythonContextCommands(InNewPackagePath, bCreateAsset);

	// Refuse an asset type without context commands, so the script never uses the asset variable without defining it
	if (ContextCommands.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GeneratePythonCommandsFromAsset: '%s' does not support Python script generation."), *EditorAssetObject->GetPathName()));
		return TArray<FString>();
	}

	static constexpr int32 PythonIndentWidth = 4;
	TArray<FString> Commands;
	const auto AddIndentedCommand = [&Commands](const int32 InIndentDepth, const FString& InCommand)
	{
		const FString Indent = FString::ChrN(InIndentDepth * PythonIndentWidth, TEXT(' '));
		Commands.Add(Indent + InCommand.Replace(TEXT("\n"), *(TEXT("\n") + Indent)));
	};

	// Copy the variables before the first command, and restore them in the outer finally block, so a variable of the script doesn't hold the asset after the script ends, also after an exception.
	// When the script runs with a separate locals dict, its variables are stored there, so read the variables with the locals builtin.
	// Read locals from the __builtins__ of a lambda, so a console variable named locals can't replace it.
	// The copy and the restore don't look up another builtin name, so a console variable named like a builtin, such as dict or __import__, can't replace one.
	Commands.Add(FString::Printf(TEXT("%s = {**%s}"), VariablesBeforeScriptVariableName, ScriptVariablesExpression));
	Commands.Add(TEXT("try:"));
	for (const FString& ContextCommand : ContextCommands)
	{
		AddIndentedCommand(1, ContextCommand);
	}

	// Turn auto recompile off around the asset's commands, so the VM compiles once after the last command
	AddIndentedCommand(1, FString::Printf(TEXT("%s = %s.%s()"),
		AutoVMRecompileVariableName,
		AssetVariableName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED_FROM_CLASS(AssetClass, IRigVMEditorAssetInterface, GetAutoVMRecompile)));
	AddIndentedCommand(1, FString::Printf(TEXT("%s.%s(False)"), AssetVariableName, *SetAutoVMRecompilePythonName));

	// Record the changes of every command in one transaction, which the finally block below cancels, so the undo history doesn't hold the new asset
	static constexpr TCHAR TransactionIndexVariableName[] = TEXT("transaction_index");
	const FString SystemLibraryPythonName = RigVMPythonUtils::ClassToPythonName(UKismetSystemLibrary::StaticClass());
	AddIndentedCommand(1, FString::Printf(TEXT("%s = %s.%s('', '%s', %s)"),
		TransactionIndexVariableName,
		*SystemLibraryPythonName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, BeginTransaction),
		*InNewPackagePath,
		AssetVariableName));

	const TCHAR* LibraryControllerVariableName = RigVMPythonUtils::ScriptVariableNames::LibraryController;
	AddIndentedCommand(1, FString::Printf(TEXT("%s.%s('%s')"),
		LibraryControllerVariableName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED(URigVMController, OpenUndoBracket),
		*InNewPackagePath));

	// Run the asset's commands in a try block, and close the undo bracket, cancel the transaction and restore auto recompile in its finally block, so these also run after an exception in a command
	AddIndentedCommand(1, TEXT("try:"));

	const TArray<FString> AssetCommands = EditorAsset->GeneratePythonCommands();
	for (const FString& AssetCommand : AssetCommands)
	{
		AddIndentedCommand(2, AssetCommand);
	}

	// When the asset has no commands, add a pass statement, so the try block is valid Python
	if (AssetCommands.IsEmpty())
	{
		AddIndentedCommand(2, TEXT("pass"));
	}

	AddIndentedCommand(1, TEXT("finally:"));
	AddIndentedCommand(2, FString::Printf(TEXT("%s.%s()"),
		LibraryControllerVariableName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED(URigVMController, CloseUndoBracket)));

	// Cancel the transaction when the script began it, which keeps the changes and removes the transaction from the undo history.
	// When the script runs inside another transaction, its index is above 0 and canceling would remove that transaction too, so end it instead.
	AddIndentedCommand(2, FString::Printf(TEXT("if %s == 0:"), TransactionIndexVariableName));
	AddIndentedCommand(3, FString::Printf(TEXT("%s.%s(%s)"),
		*SystemLibraryPythonName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, CancelTransaction),
		TransactionIndexVariableName));
	AddIndentedCommand(2, FString::Printf(TEXT("elif %s > 0:"), TransactionIndexVariableName));
	AddIndentedCommand(3, FString::Printf(TEXT("%s.%s()"),
		*SystemLibraryPythonName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, EndTransaction)));
	AddIndentedCommand(2, FString::Printf(TEXT("%s.%s(%s)"),
		AssetVariableName,
		*SetAutoVMRecompilePythonName,
		AutoVMRecompileVariableName));

	AddIndentedCommand(1, FString::Printf(TEXT("%s.%s()"),
		AssetVariableName,
		*UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED_FROM_CLASS(AssetClass, IRigVMEditorAssetInterface, RecompileVMIfRequired)));

	// Remove each variable the script added, then restore each one it overwrote, so the scope the script ran in holds what it held before.
	// The function reads the scope and the copy from default arguments, which are evaluated once where the function is defined.
	// So a copy of the same name from before the script doesn't break the restore.
	Commands.Add(TEXT("finally:"));
	AddIndentedCommand(1, FString::Printf(TEXT("def %s(script_variables=%s, variables_before=%s):"),
		RestoreVariablesFunctionName,
		ScriptVariablesExpression,
		VariablesBeforeScriptVariableName));
	AddIndentedCommand(2, TEXT("for name in {*script_variables}.difference(variables_before):"));
	AddIndentedCommand(3, TEXT("del script_variables[name]"));
	AddIndentedCommand(2, TEXT("script_variables.update(variables_before)"));
	AddIndentedCommand(1, FString::Printf(TEXT("%s()"), RestoreVariablesFunctionName));

	return Commands;
}

FAutoConsoleCommand FCmdRigVMJsonRenderNodeToPNG
(
	TEXT("RigVM.JSON.RenderNodeToPNG"),
	TEXT("Renders a node to a PNG image."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		auto PrintHelp = []()
		{
			UE_LOGF(LogRigVMDeveloper, Warning, "Valid Arguments:\n"
				"subject=/Script/RigVM.RigVMFunction_MathBoolOr - the path name of the subject (struct or graph function). alternatively you can pass a template notation.\n"
				"filepath=c:/temp/NodePreview.png\n");
			return;					
		};
		if (Args.Num() != 2)
		{
			PrintHelp();
			return;
		}
		UObject* Subject = nullptr;
		FRigVMGraphFunctionIdentifier FunctionIdentifier;
		FName TemplateNotation = NAME_None;
		FString FilePath;

		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("subject="), ESearchCase::IgnoreCase))
			{
				const FString SubjectPathName = Arg.Mid(8);
				Subject = FindObject<UObject>(nullptr, *SubjectPathName);
				if (!Subject)
				{
					const TChunkedArray<FRigVMTemplate>& Templates = FRigVMRegistry::Get().GetTemplates();
					for (const FRigVMTemplate& Template : Templates)
					{
						FString ExistingTemplateName = Template.GetName().ToString();
						ExistingTemplateName.ReplaceInline(TEXT(" "), TEXT("_"));
						if (ExistingTemplateName.Equals(SubjectPathName, ESearchCase::IgnoreCase))
						{
							TemplateNotation = Template.GetNotation();
							break;
						}
					}
					if (TemplateNotation.IsNone())
					{
						UE_LOGF(LogRigVMDeveloper, Error, "Invalid Subject '%ls'", *SubjectPathName);
						return;
					}
				}
			}
			else if (Arg.StartsWith(TEXT("filepath="), ESearchCase::IgnoreCase))
			{
				FilePath = Arg.Mid(9);
			}
			else
			{
				PrintHelp();
				return;
			}
		}

		if (Subject)
		{
			if (URigVMEditorBlueprintLibrary::RenderRigVMSubjectToPNG(Subject, FilePath))
			{
				UE_LOGF(LogRigVMDeveloper, Log, "Successfully rendered image of '%ls' to file '%ls'.", *Subject->GetPathName(), *FilePath);
			}
			else
			{
				UE_LOGF(LogRigVMDeveloper, Warning, "Error when rendering node of '%ls' to file '%ls'.", *Subject->GetPathName(), *FilePath);
			}
		}
		else if (!TemplateNotation.IsNone())
		{
			if (URigVMEditorBlueprintLibrary::RenderRigVMTemplateToPNG(TemplateNotation, FilePath))
			{
				UE_LOGF(LogRigVMDeveloper, Log, "Successfully rendered image of '%ls' to file '%ls'.", *TemplateNotation.ToString(), *FilePath);
			}
			else
			{
				UE_LOGF(LogRigVMDeveloper, Warning, "Error when rendering node of '%ls' to file '%ls'.", *TemplateNotation.ToString(), *FilePath);
			}
		}
		else
		{
			PrintHelp();
		}
	})
);

bool URigVMEditorBlueprintLibrary::RenderRigVMSubjectToPNG(UObject* InSubject, const FString& OutFileName)
{
	const URigVMSchema* Schema = nullptr;
	URigVMEditorAsset* EditorAsset = Cast<URigVMEditorAsset>(MakeRigVMAssetForSubject(InSubject, Schema));
	if (!EditorAsset)
	{
		return false;
	}

	EditorAsset->SetAutoVMRecompile(false);

	URigVMGraph* Model = EditorAsset->GetRigVMClient()->GetDefaultModel();
	if (!Model)
	{
		return false;
	}

	Model->SetSchemaClass(Schema->GetClass());

	URigVMController* Controller = EditorAsset->GetRigVMClient()->GetOrCreateController(Model);
	if (!Controller)
	{
		return false;
	}

	Controller->SetSchemaClass(Schema->GetClass());

	URigVMNode* ModelNode = nullptr;
	if (UScriptStruct* ScriptStruct = Cast<UScriptStruct>(InSubject))
	{
		if (ScriptStruct->IsChildOf(FRigVMDispatchFactory::StaticStruct()))
		{
			const FName FactoryName = FRigVMDispatchFactory::GetFactoryName(ScriptStruct);
			FName TemplateNotation = NAME_None;
			{
				FRigVMRegistryReadLock Registry;
				if (const FRigVMDispatchFactory* Factory = Registry->FindDispatchFactory_NoLock(FactoryName))
				{
					TemplateNotation = Factory->GetTemplateNotation_NoLock(Registry);
				}
			}
			if (!TemplateNotation.IsNone())
			{
				ModelNode = Controller->AddTemplateNode(TemplateNotation);
			}
		}
		else if (ScriptStruct->IsChildOf(FRigVMStruct::StaticStruct()))
		{
			ModelNode = Controller->AddUnitNode(const_cast<UScriptStruct*>(ScriptStruct));
		}
	}
	else if (URigVMLibraryNode* LibraryNode = Cast<URigVMLibraryNode>(InSubject))
	{
		ModelNode = Controller->AddFunctionReferenceNode(LibraryNode);
	}

	return RenderModelNodeToPNG(EditorAsset, ModelNode, OutFileName);
}

bool URigVMEditorBlueprintLibrary::RenderRigVMTemplateToPNG(FName InTemplateNotation, const FString& OutFileName)
{
	const FRigVMTemplate* Template = FRigVMRegistry::Get().FindTemplate(InTemplateNotation);
	if (!Template)
	{
		return false;
	}

	UObject* Subject = nullptr;
	if (const FRigVMDispatchFactory* Factory = Template->GetDispatchFactory())
	{
		Subject = Factory->GetScriptStruct();
	}
	else if (const FRigVMFunction* Function = Template->GetPrimaryPermutation())
	{
		Subject = Function->Struct;
	}
	if (!Subject)
	{
		return false;
	}

	const URigVMSchema* Schema = nullptr;
	URigVMEditorAsset* EditorAsset = Cast<URigVMEditorAsset>(MakeRigVMAssetForSubject(Subject, Schema));
	if (!EditorAsset)
	{
		return false;
	}

	EditorAsset->SetAutoVMRecompile(false);

	URigVMGraph* Model = EditorAsset->GetRigVMClient()->GetDefaultModel();
	if (!Model)
	{
		return false;
	}

	Model->SetSchemaClass(Schema->GetClass());

	URigVMController* Controller = EditorAsset->GetRigVMClient()->GetOrCreateController(Model);
	if (!Controller)
	{
		return false;
	}

	Controller->SetSchemaClass(Schema->GetClass());

	URigVMNode* ModelNode = Controller->AddTemplateNode(Template->GetNotation());
	return RenderModelNodeToPNG(EditorAsset, ModelNode, OutFileName);
}

bool URigVMEditorBlueprintLibrary::RenderModelNodeToPNG(URigVMEditorAsset* EditorAsset, URigVMNode* InModelNode, const FString& OutFileName)
{
	if (!InModelNode)
	{
		return false;
	}

	//create directory if it doesn't exist
	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutFileName), true))
	{
		UE_LOGF(LogRigVMDeveloper, Warning, "Cannot create directory for file '%ls'.", *OutFileName);
		return false;
	}

	// we only allow png extensions
	if (!OutFileName.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
	{
		UE_LOGF(LogRigVMDeveloper, Warning, "Image file '%ls' is not a PNG.", *OutFileName);
		return false;
	}

	TSharedPtr<FRigVMMinimalEnvironment> MinimalEnvironment = MakeShared<FRigVMMinimalEnvironment>(EditorAsset);
	MinimalEnvironment->SetNode(InModelNode);

	URigVMEdGraphNode* EdGraphNode = MinimalEnvironment->GetEdGraphNode();
	if (!EdGraphNode)
	{
		return false;
	}

	TSharedRef<SRigVMGraphNode> GraphNode =
		SNew(SRigVMGraphNode)
		.Enabled(true)
		.GraphNodeObj(EdGraphNode);
	
	GraphNode->SlatePrepass();

	const FVector2D DesiredSize = GraphNode->GetDesiredSize();
	const uint32 SizeX = static_cast<uint32>(DesiredSize.X);
	const uint32 SizeY = static_cast<uint32>(DesiredSize.Y);
	if (SizeX <= 0 || SizeY <= 0)
	{
		return false;
	}

	// create a render target to render to
	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(EditorAsset);
	RenderTarget->ClearColor = FLinearColor::Transparent;
	RenderTarget->InitCustomFormat(SizeX, SizeY, EPixelFormat::PF_B8G8R8A8, false);

	// render the widget into the render target
	FWidgetRenderer* WidgetRenderer = new FWidgetRenderer(true, false);
	check(WidgetRenderer);
	WidgetRenderer->DrawWidget(RenderTarget, GraphNode, GraphNode->GetCachedGeometry().Scale, DesiredSize, 0.f);
	FlushRenderingCommands();

	// read the pixels of the render target into a color array
	TArray<FColor> PixelColorData;
	ENQUEUE_RENDER_COMMAND(ReadScreenshotRTCmd)(
	[RenderTarget, &PixelColorData, SizeX, SizeY](FRHICommandListImmediate& RHICmdList)
		{
			FTextureRenderTarget2DResource* RTResource =
				static_cast<FTextureRenderTarget2DResource*>(RenderTarget->GetRenderTargetResource());
			RHICmdList.ReadSurfaceData(
				RTResource->GetTextureRHI(),
				FIntRect(0, 0, static_cast<int32>(SizeX), static_cast<int32>(SizeY)),
				PixelColorData,
				FReadSurfaceDataFlags());
		}
	);
	FlushRenderingCommands();
	BeginCleanup(WidgetRenderer);

	// ReadPixels can return fewer pixels than expected
	if (PixelColorData.Num() != SizeX * SizeY)
	{
		return false;
	}
	
	// save the color array to png
	TArray64<uint8> CompressedBitmap;
	FImageUtils::PNGCompressImageArray(RenderTarget->SizeX, RenderTarget->SizeY, TArrayView64<const FColor>(PixelColorData.GetData(), PixelColorData.Num()), CompressedBitmap);
	return FFileHelper::SaveArrayToFile(CompressedBitmap, *OutFileName);
}

UObject* URigVMEditorBlueprintLibrary::MakeRigVMAssetForSubject(UObject* InUnitOrDispatchStructOrLibraryNode, const URigVMSchema *& OutSchema)
{
	if (!InUnitOrDispatchStructOrLibraryNode)
	{
		return  nullptr;
	}

	const URigVMSchema* SchemaToUse = nullptr;

	if (UScriptStruct* ScriptStruct = Cast<UScriptStruct>(InUnitOrDispatchStructOrLibraryNode))
	{
		// find the schema that allows this struct
		for (TObjectIterator<UClass> ClassIterator; ClassIterator; ++ClassIterator)
		{
			if (!ClassIterator->IsChildOf(URigVMSchema::StaticClass()))
			{
				continue;
			}

			const URigVMSchema* Schema = ClassIterator->GetDefaultObject<URigVMSchema>();
			if (!Schema)
			{
				continue;
			}

			if (ScriptStruct->IsChildOf(FRigVMDispatchFactory::StaticStruct()))
			{
				const FName FactoryName = FRigVMDispatchFactory::GetFactoryName(ScriptStruct);
				FRigVMRegistryReadLock Registry;
				if (const FRigVMDispatchFactory* Factory = Registry->FindDispatchFactory_NoLock(FactoryName))
				{
					if (Schema->SupportsDispatchFactory_NoLock(nullptr, Factory, Registry))
					{
						SchemaToUse = Schema;
						break;
					}
				}
			}
			else if (ScriptStruct->IsChildOf(FRigVMStruct::StaticStruct()))
			{
				FRigVMRegistryReadLock Registry;
				if (const FRigVMFunction* Function = Registry->FindFunction_NoLock(ScriptStruct, *FRigVMStruct::ExecuteName.ToString()))
				{
					if (Schema->SupportsUnitFunction_NoLock(nullptr, Function, Registry))
					{
						SchemaToUse = Schema;
						break;
					}
				}
			}		
		}
	}
	else if (URigVMLibraryNode* LibraryNode = Cast<URigVMLibraryNode>(InUnitOrDispatchStructOrLibraryNode))
	{
		if (URigVMGraph* Graph = LibraryNode->GetGraph())
		{
			SchemaToUse = Graph->GetSchema();
		}
	}

	if (!SchemaToUse)
	{
		return nullptr;
	}
	OutSchema = SchemaToUse;

	UClass* RuntimeAssetClass = SchemaToUse->GetRuntimeAssetClass();
	if (!RuntimeAssetClass)
	{
		return nullptr;
	}

	UClass* EditorAssetClass = SchemaToUse->GetEditorAssetClass();
	if (!EditorAssetClass)
	{
		return nullptr;
	}

	URigVMRuntimeAsset* RuntimeAsset = NewObject<URigVMRuntimeAsset>(GetTransientPackage(), RuntimeAssetClass);
	RuntimeAsset->Initialize(EditorAssetClass);
	URigVMEditorAsset* EditorAsset = CastChecked<URigVMEditorAsset>(RuntimeAsset->GetEditorOnlyData());
	
	return EditorAsset; 
}

#undef LOCTEXT_NAMESPACE
