// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantAgentUndoStagingBackend.h"

#include "Containers/Set.h"
#include "Misc/Optional.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantAgentUndoManager.h"
#include "AIAssistantConversationTypes.h"
#include "AIAssistantLog.h"
#include "AIAssistantPendingFile.h"

namespace UE::AIAssistant
{
	namespace AgentUndoStagingBackend
	{
		// Append files whose FullPath is not already present.
		static void AppendUniqueFiles(
			TArray<FPendingFileMetadata>& InOutFiles,
			const TArray<FPendingFileMetadata>& FilesToAdd)
		{
			for (const FPendingFileMetadata& File : FilesToAdd)
			{
				const bool bAlreadyListed = InOutFiles.ContainsByPredicate(
					[&File](const FPendingFileMetadata& Existing)
					{
						return Existing.FullPath == File.FullPath;
					});
				if (!bAlreadyListed)
				{
					InOutFiles.Add(File);
				}
			}
		}

		// Number of reports whose outcome actually reverted an object's state: a
		// pre-state applied or a creation destroyed. Every skipped record is
		// left out, so a count short of the total means records went unapplied.
		static int32 CountRolledBack(const TArray<FAgentRecordRestoreReport>& Reports)
		{
			int32 NumRolledBack = 0;
			for (const FAgentRecordRestoreReport& Report : Reports)
			{
				if (Report.Outcome == EAgentRecordRestoreOutcome::Restored
					|| Report.Outcome == EAgentRecordRestoreOutcome::DestroyedCreated)
				{
					++NumRolledBack;
				}
			}
			return NumRolledBack;
		}
	}

// Tool-call scope pairing a capture window with the wrapped backend's scope.
// Holds the backend weakly: a tool call can outlive the web application's
// teardown, in which case the window is already gone and only the inner scope
// still needs its lifecycle calls.
class FAgentUndoStagingBackend::FScope final : public IToolCallScope
{
public:
	FScope(
		TWeakPtr<FAgentUndoStagingBackend> InBackend,
		TUniquePtr<IToolCallScope> InInnerScope,
		FString InCapturingToolCallId,
		TWeakObjectPtr<UTransactor> InCaptureBuffer)
		: Backend(MoveTemp(InBackend))
		, InnerScope(MoveTemp(InInnerScope))
		, CapturingToolCallId(MoveTemp(InCapturingToolCallId))
		, CaptureBuffer(MoveTemp(InCaptureBuffer))
	{
	}

	virtual ~FScope() override
	{
		// Destroyed without Complete or Abort: discard the window without
		// restoring, matching the interface contract.
		if (!CapturingToolCallId.IsEmpty())
		{
			if (TSharedPtr<FAgentUndoStagingBackend> PinnedBackend = Backend.Pin())
			{
				PinnedBackend->GetUndoManager().DiscardToolCall(CapturingToolCallId);
			}
		}
	}

	virtual void Complete() override
	{
		if (!CapturingToolCallId.IsEmpty())
		{
			if (TSharedPtr<FAgentUndoStagingBackend> PinnedBackend = Backend.Pin())
			{
				PinnedBackend->GetUndoManager().FinalizeToolCall(CapturingToolCallId);
			}
			CapturingToolCallId.Reset();
			CaptureBuffer.Reset();
		}
		if (InnerScope)
		{
			InnerScope->Complete();
		}
	}

	virtual void Abort() override
	{
		if (!CapturingToolCallId.IsEmpty())
		{
			if (TSharedPtr<FAgentUndoStagingBackend> PinnedBackend = Backend.Pin())
			{
				const TArray<FAgentRecordRestoreReport> Reports =
					PinnedBackend->GetUndoManager().AbortToolCall(CapturingToolCallId);
				if (!Reports.IsEmpty())
				{
					UE_LOGF(LogAIAssistant, Log,
						"Agent undo: rolled back %d of %d change(s) from a failed tool call",
						AgentUndoStagingBackend::CountRolledBack(Reports), Reports.Num());
				}
			}
			CapturingToolCallId.Reset();
			CaptureBuffer.Reset();
		}
		if (InnerScope)
		{
			InnerScope->Abort();
		}
	}

	virtual TWeakObjectPtr<UTransactor> GetCaptureBuffer() const override
	{
		return CaptureBuffer;
	}

private:
	TWeakPtr<FAgentUndoStagingBackend> Backend;
	TUniquePtr<IToolCallScope> InnerScope;

	/** This call's id while it is capturing; empty once it is not. */
	FString CapturingToolCallId;

	/** Buffer this call's edits are captured into; dropped when the call ends. */
	TWeakObjectPtr<UTransactor> CaptureBuffer;
};

FAgentUndoStagingBackend::FAgentUndoStagingBackend(
	TSharedPtr<IAgentStagingBackend> InInnerBackend)
	: InnerBackend(MoveTemp(InInnerBackend))
	, UndoManager(MakeUnique<FAgentUndoManager>())
{
	// Raw capture is safe: this backend owns the manager, the manager clears
	// the callback in its own destructor, and it is declared last so any
	// teardown notification would still see live members.
	UndoManager->SetOnEntriesChanged(
		[this](const TArray<FString>& ConversationIds)
		{
			for (const FString& ConversationId : ConversationIds)
			{
				EmitPendingFileList(ConversationId);
			}
		});

	// Raw is safe: the hook requires the game thread, as does this object's
	// destruction, so Remove below can never race a broadcast in flight.
	PreSavePackageHandle = UPackage::PreSavePackageWithContextEvent.AddRaw(
		this, &FAgentUndoStagingBackend::HandlePackagePreSave);
}

FAgentUndoStagingBackend::~FAgentUndoStagingBackend()
{
	UPackage::PreSavePackageWithContextEvent.Remove(PreSavePackageHandle);
}

FAgentUndoManager& FAgentUndoStagingBackend::GetUndoManager()
{
	return *UndoManager;
}

FName FAgentUndoStagingBackend::GetBackendName() const
{
	return FName(TEXT("AgentUndo"));
}

TValueOrError<TUniquePtr<IToolCallScope>, FString> FAgentUndoStagingBackend::BeginToolCall(
	const FString& ToolCallName,
	const TOptional<FString>& ToolCallId,
	const FString& ConversationId)
{
	// Calls are keyed by id, so one is needed even when the caller has none of
	// its own; a serial is enough, since nothing outside this object reads it.
	// Ids must be unique for the session: a scope closes its capture by id, so
	// a reused one would close whichever call holds it at that moment.
	static uint64 NextUnnamedToolCallSerial = 0;
	const FString CaptureId = ToolCallId.IsSet() && !ToolCallId.GetValue().IsEmpty()
		? ToolCallId.GetValue()
		: FString::Printf(TEXT("unnamed-%llu"), ++NextUnnamedToolCallSerial);

	FString CapturingToolCallId;
	{
		TValueOrError<void, FString> CaptureResult =
			UndoManager->BeginToolCall(CaptureId, ConversationId, ToolCallName);
		if (CaptureResult.HasError())
		{
			// The undo queue must never block a tool; run without rollback.
			UE_LOGF(LogAIAssistant, Warning,
				"Agent undo: capture unavailable for tool call '%ls' (%ls); "
				"the call runs without rollback support",
				*ToolCallName, *CaptureResult.GetError());
		}
		else
		{
			CapturingToolCallId = CaptureId;
		}
	}

	TUniquePtr<IToolCallScope> InnerScope;
	if (InnerBackend)
	{
		TValueOrError<TUniquePtr<IToolCallScope>, FString> InnerResult =
			InnerBackend->BeginToolCall(ToolCallName, ToolCallId, ConversationId);
		if (InnerResult.HasError())
		{
			// The tool will not run; nothing was captured yet.
			if (!CapturingToolCallId.IsEmpty())
			{
				UndoManager->DiscardToolCall(CapturingToolCallId);
			}
			return MakeError(InnerResult.StealError());
		}
		InnerScope = InnerResult.StealValue();
	}

	TWeakObjectPtr<UTransactor> CaptureBuffer;
	if (!CapturingToolCallId.IsEmpty())
	{
		CaptureBuffer = UndoManager->GetCaptureBuffer(CapturingToolCallId);
	}

	return MakeValue(TUniquePtr<IToolCallScope>(MakeUnique<FScope>(
		AsWeak(), MoveTemp(InnerScope), MoveTemp(CapturingToolCallId),
		MoveTemp(CaptureBuffer))));
}

void FAgentUndoStagingBackend::OnPendingFileDecision(const FOnPendingFileDecisionOptions& Options)
{
	const FString& ConversationId = Options.ConversationId.Id;
	if (UndoManager->IsConversationCapturing(ConversationId))
	{
		// Deciding now would drop or roll back entries while one of this
		// conversation's tools is still editing, and a reject would restore over
		// edits that call has not finished making. Refused whole rather than in
		// part, so the wrapped backend does not act on a decision this layer
		// did not.
		UE_LOGF(LogAIAssistant, Warning,
			"Agent undo: ignoring the pending-file decision for conversation '%ls'; "
			"one of its tool calls is still running",
			*ConversationId);
		// Not queued for later: the decision is refused, so the rows stay
		// pending and the user decides again once the call finishes. Re-emitted
		// so the list the user is looking at matches what is still held.
		EmitPendingFileList(ConversationId);
		return;
	}
	const TSet<FString> DecidedPackageNames = UndoManager->GetTouchedPackageNames(ConversationId);
	for (auto It = PackagesCreatedByAgent.CreateIterator(); It; ++It)
	{
		// A package that has since been discarded can never name a row again,
		// so drop it here rather than letting stale entries accumulate.
		const UPackage* Package = It->Get();
		if (!Package || DecidedPackageNames.Contains(Package->GetName()))
		{
			It.RemoveCurrent();
		}
	}
	if (Options.bAccepted || InnerBackend)
	{
		// Accept keeps the work. On reject with a file-level backend wrapped,
		// that backend owns rollback (disk state is authoritative); replaying
		// our in-memory records on top of its revert would fight it.
		UndoManager->DropConversation(ConversationId);
	}
	else
	{
		// No file-level backend: the undo queue is the rollback mechanism.
		const TArray<FAgentRecordRestoreReport> Reports =
			UndoManager->UndoAllEntries(ConversationId);
		UE_LOGF(LogAIAssistant, Log,
			"Agent undo: rejected conversation '%ls'; rolled back %d of %d change(s)",
			*ConversationId, AgentUndoStagingBackend::CountRolledBack(Reports), Reports.Num());
	}

	if (InnerBackend)
	{
		InnerBackend->OnPendingFileDecision(Options);
	}
}

void FAgentUndoStagingBackend::SetOnUpdatePendingFileList(
	FOnUpdatePendingFileList InOnUpdatePendingFileList)
{
	OnUpdatePendingFileList = MoveTemp(InOnUpdatePendingFileList);
	if (!InnerBackend)
	{
		return;
	}
	if (!OnUpdatePendingFileList)
	{
		InnerBackend->SetOnUpdatePendingFileList(nullptr);
		return;
	}
	// Route the inner backend's updates through the merge so both layers'
	// files stay visible in every emission.
	InnerBackend->SetOnUpdatePendingFileList(
		[WeakThis = AsWeak()](FUpdatePendingFileListOptions Options)
		{
			TSharedPtr<FAgentUndoStagingBackend> This = WeakThis.Pin();
			if (!This || !This->OnUpdatePendingFileList)
			{
				return;
			}
			if (Options.ConversationId.IsSet())
			{
				AgentUndoStagingBackend::AppendUniqueFiles(
					Options.Files,
					This->GetOwnPendingFiles(Options.ConversationId->Id));
			}
			This->OnUpdatePendingFileList(MoveTemp(Options));
		});
}

TArray<FPendingFileMetadata> FAgentUndoStagingBackend::GetPendingFiles(
	const FString& ConversationId) const
{
	TArray<FPendingFileMetadata> Files;
	if (InnerBackend)
	{
		// The file-level backend's metadata is authoritative for shared files.
		Files = InnerBackend->GetPendingFiles(ConversationId);
	}
	AgentUndoStagingBackend::AppendUniqueFiles(Files, GetOwnPendingFiles(ConversationId));
	return Files;
}

void FAgentUndoStagingBackend::Reset()
{
	UndoManager->DropAll(TEXT("staging backend reset"));
	PackagesCreatedByAgent.Reset();
	if (InnerBackend)
	{
		InnerBackend->Reset();
	}
}

TArray<FPendingFileMetadata> FAgentUndoStagingBackend::GetOwnPendingFiles(
	const FString& ConversationId) const
{
	TArray<FPendingFileMetadata> Files;
	for (const FString& PackageName : UndoManager->GetTouchedPackageNames(ConversationId))
	{
		TOptional<EPendingFileStatus> KnownStatus;
		if (WasPackageCreatedByAgent(PackageName))
		{
			KnownStatus = EPendingFileStatus::Added;
		}
		if (TOptional<FPendingFileMetadata> File =
				MakePendingFileForPackage(PackageName, KnownStatus))
		{
			Files.Add(MoveTemp(*File));
		}
	}
	return Files;
}

void FAgentUndoStagingBackend::RecordPackageCreatedByAgent(UPackage& Package)
{
	PackagesCreatedByAgent.Add(&Package);
}

bool FAgentUndoStagingBackend::WasPackageCreatedByAgent(const FString& LongPackageName) const
{
	// Enforced rather than only documented: FindPackage is fatal while garbage
	// collection holds the UObject hash tables or while package data is being
	// serialized, so reaching this from inside a save is the easy mistake.
	check(IsInGameThread());

	UPackage* Package = FindPackage(nullptr, *LongPackageName);
	return Package && PackagesCreatedByAgent.Contains(Package);
}

void FAgentUndoStagingBackend::HandlePackagePreSave(
	UPackage* Package, FObjectPreSaveContext Context)
{
	// The undo manager, the created-package set, and this object's own
	// destruction all belong to the game thread. A save raised on a worker
	// cannot be served here, so the package reports Modified rather than
	// Added; ensure rather than check because the engine's only broadcaster
	// is documented game-thread-only and this is not known to happen.
	if (!ensure(IsInGameThread()))
	{
		return;
	}

	// A procedural save carries no user or agent edit, so it should not be
	// treated as an agent edit.
	if (!Package
		|| Context.IsProceduralSave()
		|| !UndoManager->IsAnyToolCallOpen()
		|| !Package->HasAnyPackageFlags(PKG_NewlyCreated))
	{
		return;
	}
	RecordPackageCreatedByAgent(*Package);
}

void FAgentUndoStagingBackend::EmitPendingFileList(const FString& ConversationId)
{
	if (!OnUpdatePendingFileList)
	{
		return;
	}
	FUpdatePendingFileListOptions Options;
	Options.ConversationId.Emplace(MakeConversationId(ConversationId));
	Options.Files = GetPendingFiles(ConversationId);
	OnUpdatePendingFileList(MoveTemp(Options));
}

} // namespace UE::AIAssistant
