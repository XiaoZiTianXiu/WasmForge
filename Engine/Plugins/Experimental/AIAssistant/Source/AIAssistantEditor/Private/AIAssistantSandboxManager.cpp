// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantSandboxManager.h"

#include "Async/UniqueLock.h"
#include "CoreGlobals.h"
#include "Misc/Optional.h"

#include "AIAssistantLog.h"
#include "AIAssistantMessages.h"
#include "AIAssistantPendingFile.h"
#include "ToolsetRegistry/SandboxLibrary.h"

#include "ISandboxInstance.h"
#include "ISandboxManager.h"
#include "IFileSandboxCoreModule.h"
#include "Types/SandboxedFileChangeInfo.h"
#include "Data/SandboxMetaData.h"
#include "Types/EBreakBehavior.h"
#include "AIAssistantSandboxMetaData.h"

namespace
{
	static const TCHAR* EDASandboxName = TEXT("Epic Developer Assistant");
}

namespace UE::AIAssistant
{
	using UE::ToolsetRegistry::FGlobalSandbox;

	// Bundles the active sandbox instance, its root directory, and its loaded metadata.
	struct FActiveSandboxContext
	{
		UE::FileSandboxCore::ISandboxInstance* Instance = nullptr;
		FString SandboxDir;
		FFileSandboxCore_SandboxMetaData MetaData;
	};

	static TOptional<FActiveSandboxContext> GetActiveSandboxContext()
	{
		using namespace UE::FileSandboxCore;
		if (!IFileSandboxCoreModule::IsAvailable()) return {};
		ISandboxInstance* Instance =
			IFileSandboxCoreModule::Get().GetSandboxManager().GetActiveSandboxInstance();
		if (!Instance) return {};

		FString SandboxDir = Instance->GetRootDirectory();
		TOptional<FFileSandboxCore_SandboxMetaData> MaybeMetaData = LoadMetaData(SandboxDir);
		if (!MaybeMetaData.IsSet()) return {};

		return FActiveSandboxContext{Instance, MoveTemp(SandboxDir), MoveTemp(*MaybeMetaData)};
	}

	FAgentSandboxManager::FAgentSandboxManager(
		FOnUpdatePendingFileList InOnUpdatePendingFileList)
		: OnUpdatePendingFileList(MoveTemp(InOnUpdatePendingFileList))
	{
		using namespace UE::FileSandboxCore;
		check(IFileSandboxCoreModule::IsAvailable());
		ISandboxManager& FileSandboxManager =
			IFileSandboxCoreModule::Get().GetSandboxManager();

		auto& OnPostStartup = FileSandboxManager.OnPostSandboxStartup();
		SandboxStartupHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			OnPostStartup, OnPostStartup.AddLambda(
				[this](ISandboxInstance& Instance)
				{
					HandleSandboxStarted(Instance);
				}));

		auto& OnPreShutdown = FileSandboxManager.OnPreSandboxShutdown();
		SandboxPreShutdownHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			OnPreShutdown, OnPreShutdown.AddLambda(
				[this](ISandboxInstance& Instance)
				{
					HandlePreSandboxShutdown(Instance);
				}));

		auto& OnPostShutdown = FileSandboxManager.OnPostSandboxShutdown();
		SandboxPostShutdownHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			OnPostShutdown, OnPostShutdown.AddLambda(
				[this]()
				{
					HandlePostSandboxShutdown();
				}));
	}

	// -------------------------------------------------------------------------
	// Sandbox lifecycle event handlers
	// -------------------------------------------------------------------------

	void FAgentSandboxManager::HandleSandboxStarted(
		UE::FileSandboxCore::ISandboxInstance& Instance)
	{
		check(IsInGameThread());
		const FString SandboxName = Instance.GetInitialMetaData().Name;

		// Subscribe to file-change notifications so the pending list stays in sync
		// whenever files are added, modified, or removed in this sandbox.
		auto& OnFilesChanged = Instance.OnSandboxedFilesChanged();
		SandboxFilesChangedHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			OnFilesChanged, OnFilesChanged.AddLambda(
				[this, SandboxName]()
				{
					HandleSandboxFilesChanged(SandboxName);
				}));

		// Populate the pending list immediately for any conversation that was already
		// tracking this sandbox (e.g., the user re-entered a sandbox mid-session).
		HandleSandboxFilesChanged(SandboxName);
	}

	void FAgentSandboxManager::HandlePreSandboxShutdown(
		UE::FileSandboxCore::ISandboxInstance& Instance)
	{
		// Unregister before the instance is destroyed so the handle doesn't dangle.
		SandboxFilesChangedHandle.Reset();
		SetShuttingDownName(Instance.GetInitialMetaData().Name);
	}

	void FAgentSandboxManager::HandleSandboxFilesChanged(const FString& SandboxName)
	{
		check(IsInGameThread());
		for (const TTuple<FString, FString>& Pair : SandboxNameByConversationId)
		{
			if (Pair.Value == SandboxName && OnUpdatePendingFileList)
			{
				OnUpdatePendingFileList(BuildPendingFileListOptions(Pair.Key));
			}
		}
	}

	void FAgentSandboxManager::HandlePostSandboxShutdown()
	{
		check(IsInGameThread());
		TOptional<FString> ShuttingDownName = TakeShuttingDownName();
		if (!ShuttingDownName.IsSet()) return;

		for (const TTuple<FString, FString>& Pair : SandboxNameByConversationId)
		{
			if (Pair.Value == *ShuttingDownName && OnUpdatePendingFileList)
			{
				FUpdatePendingFileListOptions ClearOptions;
				ClearOptions.ConversationId.Emplace(MakeConversationId(Pair.Key));
				OnUpdatePendingFileList(MoveTemp(ClearOptions));
			}
		}
	}

	// -------------------------------------------------------------------------
	// Sandbox state queries
	// -------------------------------------------------------------------------

	bool FAgentSandboxManager::IsSandboxActive() const
	{
		return GetCurrentActiveSandboxName().IsSet();
	}

	bool FAgentSandboxManager::IsAssistantSandboxActive() const
	{
		TOptional<FString> Name = GetCurrentActiveSandboxName();
		return Name.IsSet() && Name.GetValue() == EDASandboxName;
	}

	// -------------------------------------------------------------------------
	// Tool call coordination
	// -------------------------------------------------------------------------

	FAgentSandboxManager::FSandboxToolCallScope::FSandboxToolCallScope(
		TSharedRef<FAgentSandboxManager> InManager,
		FString InConversationId,
		TSet<FString> InPriorSandboxFiles)
		: Manager(MoveTemp(InManager))
		, ConversationId(MoveTemp(InConversationId))
		, PriorSandboxFiles(MoveTemp(InPriorSandboxFiles))
	{
	}

	void FAgentSandboxManager::FSandboxToolCallScope::Complete()
	{
		check(IsInGameThread());
		Manager->RecordSandboxForConversation(ConversationId);
		Manager->UpdateFileAttributionMetadata(ConversationId, PriorSandboxFiles);
	}

	TValueOrError<TUniquePtr<IToolCallScope>, FString>
	FAgentSandboxManager::BeginToolCall(
		const FString& ToolCallName,
		const TOptional<FString>& ToolCallId,
		const FString& ConversationId)
	{
		TOptional<FString> MaybeActiveSandbox = GetCurrentActiveSandboxName();
		if (MaybeActiveSandbox.IsSet())
		{
			const FString& ActiveSandboxName = *MaybeActiveSandbox;
			if (ActiveSandboxName != EDASandboxName)
			{
				// A different sandbox is active. Return an error so the caller can
				// log it with appropriate context and surface it to the agent.
				return MakeError(FString::Printf(
					TEXT("Cannot enter %s: sandbox '%s' is already active."),
					EDASandboxName, *ActiveSandboxName));
			}
			// Already in the correct sandbox - fall through to snapshot.
		}
		else
		{
			// No sandbox is currently active - enter the Epic Developer Assistant sandbox.
			if (!EnterSandbox(EDASandboxName, TEXT("AI Assistant agent changes")))
			{
				return MakeError(FString::Printf(
					TEXT("Failed to enter %s before tool execution"), EDASandboxName));
			}
		}

		// Snapshot files already in the sandbox so Complete() can attribute only the delta.
		TSet<FString> PriorSandboxFiles;
		for (const UE::FileSandboxCore::FSandboxedFileChangeInfo& Change : FGlobalSandbox::GetChanges())
		{
			PriorSandboxFiles.Add(Change.Path);
		}

		TUniquePtr<IToolCallScope> Scope =
			MakeUnique<FSandboxToolCallScope>(AsShared(), ConversationId, MoveTemp(PriorSandboxFiles));
		return MakeValue(MoveTemp(Scope));
	}

	// -------------------------------------------------------------------------
	// Conversation sandbox tracking
	// -------------------------------------------------------------------------

	void FAgentSandboxManager::RecordSandboxForConversation(const FString& ConversationId)
	{
		check(IsInGameThread());
		FString SandboxName = FGlobalSandbox::GetActiveName();
		if (!SandboxName.IsEmpty())
		{
			SandboxNameByConversationId.Add(ConversationId, SandboxName);
		}
	}

	FUpdatePendingFileListOptions FAgentSandboxManager::BuildPendingFileListOptions(
		const FString& ConversationId) const
	{
		FUpdatePendingFileListOptions Options;
		Options.ConversationId.Emplace(MakeConversationId(ConversationId));

		TArray<UE::FileSandboxCore::FSandboxedFileChangeInfo> SandboxChanges =
			FGlobalSandbox::GetChanges();
		for (const UE::FileSandboxCore::FSandboxedFileChangeInfo& Change : SandboxChanges)
		{
			EPendingFileStatus Status = EPendingFileStatus::Modified;
			switch (Change.Action)
			{
			case UE::FileSandboxCore::ESandboxFileChange::Added:
				Status = EPendingFileStatus::Added;
				break;
			case UE::FileSandboxCore::ESandboxFileChange::Removed:
				Status = EPendingFileStatus::Removed;
				break;
			case UE::FileSandboxCore::ESandboxFileChange::Edited:
			case UE::FileSandboxCore::ESandboxFileChange::None:
				Status = EPendingFileStatus::Modified;
				break;
			}
			if (TOptional<FPendingFileMetadata> FileMetadata =
				MakePendingFileForFile(Change.Path, Status))
			{
				Options.Files.Add(MoveTemp(*FileMetadata));
			}
		}

		return Options;
	}

	// -------------------------------------------------------------------------
	// File decision handling
	// -------------------------------------------------------------------------

	void FAgentSandboxManager::OnPendingFileDecision(
		const FOnPendingFileDecisionOptions& Options)
	{
		check(IsInGameThread());
		const FString& ConversationId = Options.ConversationId.Id;

		if (IsAssistantSandboxActive())
		{
			TOptional<TArray<FString>> ConversationFiles =
				GetConversationFilesFromSandboxMetadata(ConversationId);
			if (!ConversationFiles.IsSet())
			{
				UE_LOGF(LogAIAssistant, Error,
					"No file attribution found for conversation %ls; nothing %s",
					*ConversationId,
					Options.bAccepted ? "persisted" : "discarded");
				return;
			}

			if (Options.bAccepted)
			{
				if (!PersistSandboxFiles(*ConversationFiles))
				{
					UE_LOGF(LogAIAssistant, Error,
						"Failed to persist sandbox changes for conversation %ls",
						*ConversationId);
					return;
				}
				UE_LOGF(LogAIAssistant, Display,
					"Sandbox changes persisted for conversation: %ls", *ConversationId);
			}
			else
			{
				DiscardSandboxFiles(*ConversationFiles);
				UE_LOGF(LogAIAssistant, Display,
					"Sandbox changes discarded for conversation: %ls", *ConversationId);
			}

			const bool bAllConversationsDone =
				RemoveConversationFromSandboxMetadata(ConversationId);
			if (bAllConversationsDone)
			{
				LeaveSandbox();
			}
		}
		else
		{
			UE_LOGF(LogAIAssistant, Warning,
				"Pending file decision for conversation %ls ignored: "
				"%ls sandbox is no longer active", *ConversationId,
				EDASandboxName);
		}

		SandboxNameByConversationId.Remove(ConversationId);
	}

	// -------------------------------------------------------------------------
	// State management
	// -------------------------------------------------------------------------

	void FAgentSandboxManager::Reset()
	{
		check(IsInGameThread());
		SandboxNameByConversationId.Empty();
		TakeShuttingDownName();
	}

	// -------------------------------------------------------------------------
	// ShuttingDownSandboxName accessors
	// -------------------------------------------------------------------------

	void FAgentSandboxManager::SetShuttingDownName(FString Name)
	{
		UE::TUniqueLock Lock(ShuttingDownMutex);
		ShuttingDownSandboxName.Emplace(MoveTemp(Name));
	}

	TOptional<FString> FAgentSandboxManager::TakeShuttingDownName()
	{
		UE::TUniqueLock Lock(ShuttingDownMutex);
		TOptional<FString> Name = MoveTemp(ShuttingDownSandboxName);
		ShuttingDownSandboxName.Reset();
		return Name;
	}

	// -------------------------------------------------------------------------
	// Global sandbox operations (private)
	// -------------------------------------------------------------------------

	TOptional<FString> FAgentSandboxManager::GetCurrentActiveSandboxName() const
	{
		FString Name = FGlobalSandbox::GetActiveName();
		if (Name.IsEmpty()) return {};
		return Name;
	}

	bool FAgentSandboxManager::EnterSandbox(const FString& Name, const FString& Description)
	{
		return FGlobalSandbox::Enter(Name, Description);
	}

	void FAgentSandboxManager::LeaveSandbox()
	{
		FGlobalSandbox::Leave();
	}

	bool FAgentSandboxManager::PersistSandboxFiles(const TArray<FString>& Files)
	{
		return FGlobalSandbox::Persist(Files);
	}

	void FAgentSandboxManager::DiscardSandboxFiles(const TArray<FString>& Files)
	{
		FGlobalSandbox::DiscardFiles(Files);
	}

	// -------------------------------------------------------------------------
	// Sandbox metadata operations (private)
	// -------------------------------------------------------------------------

	TOptional<TArray<FString>> FAgentSandboxManager::GetConversationFilesFromSandboxMetadata(
		const FString& ConversationId) const
	{
		TOptional<FActiveSandboxContext> Context = GetActiveSandboxContext();
		if (!Context.IsSet()) return {};

		const FAIAssistantAgentWorkflowMetaData* Attribution =
			Context->MetaData.CustomData.FindData<FAIAssistantAgentWorkflowMetaData>();
		if (!Attribution) return {};

		const FAIAssistantConversationFiles* FileList =
			Attribution->FilesByConversation.Find(ConversationId);
		if (!FileList) return {};

		return FileList->Files;
	}

	void FAgentSandboxManager::UpdateFileAttributionMetadata(
		const FString& ConversationId, const TSet<FString>& PriorSandboxFiles)
	{
		using namespace UE::FileSandboxCore;

		TOptional<FActiveSandboxContext> Context = GetActiveSandboxContext();
		if (!Context.IsSet()) return;

		ISandboxInstance* Instance = Context->Instance;
		const FString& SandboxDir = Context->SandboxDir;
		FFileSandboxCore_SandboxMetaData& MetaData = Context->MetaData;
		FAIAssistantAgentWorkflowMetaData& Attribution =
			MetaData.CustomData.FindOrAddData<FAIAssistantAgentWorkflowMetaData>();

		TArray<FString>& Files =
			Attribution.FilesByConversation.FindOrAdd(ConversationId).Files;
		Instance->EnumerateFileChanges(
			[&Files, &PriorSandboxFiles](const FSandboxedFileChangeInfo& Info) -> EBreakBehavior
			{
				// Only attribute files that are new since the pre-tool snapshot.
				if (!PriorSandboxFiles.Contains(Info.Path))
				{
					Files.AddUnique(Info.Path);
				}
				return EBreakBehavior::Continue;
			},
			EFileEnumerationFlags::All);

		SaveMetaData(MetaData, SandboxDir);
	}

	bool FAgentSandboxManager::RemoveConversationFromSandboxMetadata(const FString& ConversationId)
	{
		using namespace UE::FileSandboxCore;
		TOptional<FActiveSandboxContext> Context = GetActiveSandboxContext();
		if (!Context.IsSet()) return true;

		ISandboxInstance* Instance = Context->Instance;
		const FString& SandboxDir = Context->SandboxDir;
		FFileSandboxCore_SandboxMetaData& MetaData = Context->MetaData;
		FAIAssistantAgentWorkflowMetaData* Attribution =
			MetaData.CustomData.FindData<FAIAssistantAgentWorkflowMetaData>();
		if (!Attribution) return true;

		Attribution->FilesByConversation.Remove(ConversationId);

		// Collect files still tracked in remaining metadata entries.
		TSet<FString> RemainingTrackedFiles;
		for (const auto& Pair : Attribution->FilesByConversation)
		{
			for (const FString& File : Pair.Value.Files)
			{
				RemainingTrackedFiles.Add(File);
			}
		}

		// Check if any of those files are still active changes in the sandbox.
		// Stale entries from previous sandbox sessions reference files that are no
		// longer in the current sandbox, so they do not block leaving.
		bool bHasActiveChanges = false;
		if (!RemainingTrackedFiles.IsEmpty())
		{
			Instance->EnumerateFileChanges(
				[&bHasActiveChanges, &RemainingTrackedFiles](
					const FSandboxedFileChangeInfo& Info) -> EBreakBehavior
				{
					if (RemainingTrackedFiles.Contains(Info.Path))
					{
						bHasActiveChanges = true;
						return EBreakBehavior::Break;
					}
					return EBreakBehavior::Continue;
				},
				EFileEnumerationFlags::All);
		}

		const bool bAllDone = !bHasActiveChanges;
		SaveMetaData(MetaData, SandboxDir);
		return bAllDone;
	}

} // namespace UE::AIAssistant
