// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantAgentUndoManager.h"

#include "BlueprintCompilationManager.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorSupportDelegates.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"
#include "ToolsetRegistry/UndoCaptureParticipant.h"
#include "UObject/Package.h"
#include "UObject/PackageReload.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantAgentCaptureTransaction.h"
#include "AIAssistantAgentTransBuffer.h"
#include "AIAssistantLog.h"

namespace UE::AIAssistant
{
	namespace AgentUndoManager
	{
		static constexpr int32 DefaultMaxQueuedMb = 64;

		static SIZE_T GetConfiguredMaxQueuedBytes()
		{
			int32 MaxQueuedMb = -1;
			if (!GConfig
				|| !GConfig->GetInt(TEXT("AIAssistant"), TEXT("AgentUndoQueueMaxMB"),
					MaxQueuedMb, GEditorPerProjectIni)
				|| MaxQueuedMb < 0)
			{
				MaxQueuedMb = DefaultMaxQueuedMb;
			}
			return static_cast<SIZE_T>(MaxQueuedMb) * 1024 * 1024;
		}

		// Hand the assets a rollback touched to the undo capture participants, so editor
		// state they keep out of captures is rebuilt from what was restored.
		static void NotifyRolledBack(TConstArrayView<FAgentUndoRecordStore*> Stores)
		{
			TArray<UObject*> RestoredAssets;
			for (const FAgentUndoRecordStore* Store : Stores)
			{
				for (UObject* Asset : Store->GetTouchedAssets())
				{
					RestoredAssets.AddUnique(Asset);
				}
			}
			UE::ToolsetRegistry::NotifyUndoCaptureRolledBack(RestoredAssets);
		}
	}

	FAgentUndoManager::FAgentUndoManager()
		: MaxQueuedBytes(AgentUndoManager::GetConfiguredMaxQueuedBytes())
	{
		check(IsInGameThread());

		ObjectsReinstancedHandle = FCoreUObjectDelegates::OnObjectsReinstanced.AddRaw(
			this, &FAgentUndoManager::HandleObjectsReinstanced);
		PreBeginPIEHandle = UE::Editor::PIE::OnPreBegin.AddRaw(
			this, &FAgentUndoManager::HandlePreBeginPIE);
		PrepareToCleanseHandle = FEditorSupportDelegates::PrepareToCleanseEditorObject.AddRaw(
			this, &FAgentUndoManager::HandlePrepareToCleanse);
		MapChangeHandle = FEditorDelegates::MapChange.AddRaw(
			this, &FAgentUndoManager::HandleMapChange);
		MapOpenedHandle = FEditorDelegates::OnMapOpened.AddRaw(
			this, &FAgentUndoManager::HandleMapOpened);
		PackageReloadedHandle = FCoreUObjectDelegates::OnPackageReloaded.AddRaw(
			this, &FAgentUndoManager::HandlePackageReloaded);
	}

	FAgentUndoManager::~FAgentUndoManager()
	{
		check(IsInGameThread());

		FCoreUObjectDelegates::OnObjectsReinstanced.Remove(ObjectsReinstancedHandle);
		UE::Editor::PIE::OnPreBegin.Remove(PreBeginPIEHandle);
		FEditorSupportDelegates::PrepareToCleanseEditorObject.Remove(PrepareToCleanseHandle);
		FEditorDelegates::MapChange.Remove(MapChangeHandle);
		FEditorDelegates::OnMapOpened.Remove(MapOpenedHandle);
		FCoreUObjectDelegates::OnPackageReloaded.Remove(PackageReloadedHandle);

		// Owner teardown: DropAll must not call back into a client that may
		// itself be mid-destruction.
		OnEntriesChanged = nullptr;

		DropAll(TEXT("agent undo manager shutting down"));
	}

	TValueOrError<void, FString> FAgentUndoManager::BeginToolCall(
		const FString& ToolCallId,
		const FString& ConversationId,
		const FString& ToolCallName)
	{
		check(IsInGameThread());

		if (ToolCallId.IsEmpty())
		{
			return MakeError(FString(TEXT("A tool call id is required to capture")));
		}
		if (ToolCallCaptures.Contains(ToolCallId))
		{
			return MakeError(FString::Printf(
				TEXT("Tool call '%s' is already capturing"), *ToolCallId));
		}
		if (GIsTransacting)
		{
			return MakeError(FString(
				TEXT("Cannot capture while an undo or redo is being applied")));
		}
		if (IsEditorsOwnTransactionActive())
		{
			return MakeError(FString(
				TEXT("Cannot capture while another transaction is active")));
		}

		// Stale assets resolved by the tool would otherwise compile-on-load and
		// reinstance inside this call; drain that work first. Whichever buffer
		// is installed now takes the drained work, so a call beginning inside
		// another call's span drains into that call.
		FBlueprintCompilationManager::FlushCompilationQueueAndReinstance();

		TUniquePtr<FToolCallCapture> Capture = MakeUnique<FToolCallCapture>();
		Capture->ConversationId = ConversationId;
		Capture->ToolCallName = ToolCallName;

		// One buffer per call, so a creation can be attributed by which buffer
		// is installed and one call's edits cannot land in another's store. Its
		// engine-side records exist only to make Modify() fire; the rollback
		// records live in the store below.
		Capture->Buffer.Reset(NewObject<UAIAssistantAgentTransBuffer>());
		Capture->Store = MakeShared<FAgentUndoRecordStore>();

		// Wired before any span installs the buffer, so the first span's
		// transaction begins with the store already in place.
		Capture->Buffer->SetRecordStore(Capture->Store);
		// The editor resets undo once what came before can no longer be undone, as when a Level Instance edit is entered.
		Capture->Buffer->SetOnReset([this, ToolCallId]
		{
			DropToolCallRecordsSoFar(ToolCallId);
		});
		Capture->Tracker = MakeUnique<FAgentCreatedObjectTracker>(Capture->Buffer.Get());

		ToolCallCaptures.Add(ToolCallId, MoveTemp(Capture));
		return MakeValue();
	}

	void FAgentUndoManager::FinalizeToolCall(const FString& ToolCallId)
	{
		check(IsInGameThread());
		const TUniquePtr<FToolCallCapture>* Capture = ToolCallCaptures.Find(ToolCallId);
		if (!Capture)
		{
			return;
		}

		const FString ConversationId = (*Capture)->ConversationId;
		const FString ToolCallName = (*Capture)->ToolCallName;
		TSharedPtr<FAgentUndoRecordStore> Store = CloseToolCall(ToolCallId);
		if (!Store || Store->IsEmpty())
		{
			return;
		}
		TUniquePtr<FAgentUndoEntry> Entry = MakeUnique<FAgentUndoEntry>();
		Entry->ConversationId = ConversationId;
		Entry->ToolCallName = ToolCallName;
		Entry->Records = MoveTemp(Store);
		Entries.Add(MoveTemp(Entry));
		EnforceQueueBudget();
		NotifyEntriesChanged({ConversationId});
	}

	TArray<FAgentRecordRestoreReport> FAgentUndoManager::AbortToolCall(const FString& ToolCallId)
	{
		check(IsInGameThread());
		TSharedPtr<FAgentUndoRecordStore> Store = CloseToolCall(ToolCallId);
		if (!Store)
		{
			return {};
		}
		Store->BlockSupersededRestores(CollectHeldCaptures());
		TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();
		AgentUndoManager::NotifyRolledBack({Store.Get()});
		return Reports;
	}

	void FAgentUndoManager::DiscardToolCall(const FString& ToolCallId)
	{
		check(IsInGameThread());
		const TUniquePtr<FToolCallCapture>* Capture = ToolCallCaptures.Find(ToolCallId);
		if (!Capture)
		{
			return;
		}
		UE_LOGF(LogAIAssistant, Verbose,
			"Agent undo: discarding the capture for tool call '%ls'",
			*(*Capture)->ToolCallName);
		TSharedPtr<FAgentUndoRecordStore> Store = CloseToolCall(ToolCallId);
		if (Store)
		{
			BlockRestoresOverKeptWork(*Store);
		}
	}

	bool FAgentUndoManager::IsToolCallOpen(const FString& ToolCallId) const
	{
		check(IsInGameThread());
		return ToolCallCaptures.Contains(ToolCallId);
	}

	TWeakObjectPtr<UTransactor> FAgentUndoManager::GetCaptureBuffer(
		const FString& ToolCallId) const
	{
		check(IsInGameThread());
		const TUniquePtr<FToolCallCapture>* Capture = ToolCallCaptures.Find(ToolCallId);
		return Capture ? (*Capture)->Buffer.Get() : nullptr;
	}

	bool FAgentUndoManager::IsAnyToolCallOpen() const
	{
		check(IsInGameThread());
		return !ToolCallCaptures.IsEmpty();
	}

	bool FAgentUndoManager::IsConversationCapturing(const FString& ConversationId) const
	{
		check(IsInGameThread());
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			if (Pair.Value->ConversationId == ConversationId)
			{
				return true;
			}
		}
		return false;
	}

	bool FAgentUndoManager::IsEditorsOwnTransactionActive() const
	{
		if (!GEditor || !GEditor->Trans || !GEditor->Trans->IsActive())
		{
			return false;
		}

		// A span of another call has its buffer installed, and that call's
		// transaction is no reason to refuse this one.
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			if (GEditor->Trans == Pair.Value->Buffer.Get())
			{
				return false;
			}
		}
		return true;
	}

	TOptional<TArray<FAgentRecordRestoreReport>> FAgentUndoManager::UndoLastEntry(
		const FString& ConversationId)
	{
		check(IsInGameThread());
		for (int32 EntryIndex = Entries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			if (Entries[EntryIndex]->ConversationId != ConversationId)
			{
				continue;
			}
			TUniquePtr<FAgentUndoEntry> Entry = MoveTemp(Entries[EntryIndex]);
			Entries.RemoveAt(EntryIndex);
			Entry->Records->BlockSupersededRestores(CollectHeldCaptures());
			TArray<FAgentRecordRestoreReport> Reports = Entry->Records->RestoreAll();
			AgentUndoManager::NotifyRolledBack({Entry->Records.Get()});
			NotifyEntriesChanged({ConversationId});
			return Reports;
		}
		return {};
	}

	TArray<FAgentRecordRestoreReport> FAgentUndoManager::UndoAllEntries(
		const FString& ConversationId)
	{
		check(IsInGameThread());
		TArray<TUniquePtr<FAgentUndoEntry>> UndoneEntries;
		for (int32 EntryIndex = Entries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			if (Entries[EntryIndex]->ConversationId == ConversationId)
			{
				UndoneEntries.Add(MoveTemp(Entries[EntryIndex]));
				Entries.RemoveAt(EntryIndex);
			}
		}
		if (UndoneEntries.IsEmpty())
		{
			return {};
		}

		// Taken out first, so what is left to outrank these records is only
		// other conversations' entries and the calls still capturing.
		const FAgentHeldCaptures HeldCaptures = CollectHeldCaptures();
		TArray<FAgentUndoRecordStore*> Stores;
		for (const TUniquePtr<FAgentUndoEntry>& Entry : UndoneEntries)
		{
			Entry->Records->BlockSupersededRestores(HeldCaptures);
			Stores.Add(Entry->Records.Get());
		}
		TArray<FAgentRecordRestoreReport> Reports =
			FAgentUndoRecordStore::RestoreAllNewestFirst(Stores);
		AgentUndoManager::NotifyRolledBack(Stores);
		NotifyEntriesChanged({ConversationId});
		return Reports;
	}

	TSet<FString> FAgentUndoManager::GetTouchedPackageNames(const FString& ConversationId) const
	{
		TSet<FString> PackageNames;
		for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
		{
			if (Entry->ConversationId == ConversationId)
			{
				PackageNames.Append(Entry->Records->GetTouchedPackageNames());
			}
		}
		return PackageNames;
	}

	void FAgentUndoManager::SetOnEntriesChanged(
		TFunction<void(const TArray<FString>&)> InOnEntriesChanged)
	{
		OnEntriesChanged = MoveTemp(InOnEntriesChanged);
	}

	int32 FAgentUndoManager::GetEntryCount(const FString& ConversationId) const
	{
		int32 Count = 0;
		for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
		{
			if (Entry->ConversationId == ConversationId)
			{
				++Count;
			}
		}
		return Count;
	}

	void FAgentUndoManager::DropConversation(const FString& ConversationId)
	{
		check(IsInGameThread());
		TArray<TUniquePtr<FAgentUndoEntry>> DroppedEntries;
		for (int32 EntryIndex = Entries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			if (Entries[EntryIndex]->ConversationId == ConversationId)
			{
				DroppedEntries.Add(MoveTemp(Entries[EntryIndex]));
				Entries.RemoveAt(EntryIndex);
			}
		}
		if (DroppedEntries.IsEmpty())
		{
			return;
		}
		for (const TUniquePtr<FAgentUndoEntry>& Entry : DroppedEntries)
		{
			BlockRestoresOverKeptWork(*Entry->Records);
		}
		NotifyEntriesChanged({ConversationId});
	}

	void FAgentUndoManager::DropAll(const FString& Reason)
	{
		check(IsInGameThread());
		TArray<FString> CapturingIds;
		ToolCallCaptures.GetKeys(CapturingIds);
		for (const FString& CapturingId : CapturingIds)
		{
			UE_LOGF(LogAIAssistant, Warning,
				"Agent undo: discarding the capture for tool call '%ls' (%ls); "
				"its changes can no longer be rolled back",
				*ToolCallCaptures[CapturingId]->ToolCallName, *Reason);
			// Never restore into a world that is changing underneath us; just
			// close the capture machinery and discard the records.
			(void)CloseToolCall(CapturingId);
		}
		if (!Entries.IsEmpty())
		{
			UE_LOGF(LogAIAssistant, Log,
				"Agent undo: dropping %d queued entr%ls (%ls)",
				Entries.Num(), Entries.Num() == 1 ? TEXT("y") : TEXT("ies"), *Reason);
			TArray<FString> AffectedConversations;
			for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
			{
				AffectedConversations.AddUnique(Entry->ConversationId);
			}
			Entries.Reset();
			NotifyEntriesChanged(AffectedConversations);
		}
	}

	TSharedPtr<FAgentUndoRecordStore> FAgentUndoManager::CloseToolCall(const FString& ToolCallId)
	{
		TUniquePtr<FToolCallCapture>* Found = ToolCallCaptures.Find(ToolCallId);
		if (!Found)
		{
			return nullptr;
		}
		TUniquePtr<FToolCallCapture> Capture = MoveTemp(*Found);
		ToolCallCaptures.Remove(ToolCallId);

		if (Capture->Tracker && Capture->Store)
		{
			Capture->Tracker->FlushTo(*Capture->Store);
		}
		Capture->Tracker.Reset();

		// Unwired rather than ended: the transaction belongs to whichever span
		// installed the buffer, and a span still running would otherwise go on
		// recording into a call that has finished.
		if (UAIAssistantAgentTransBuffer* Buffer = Capture->Buffer.Get())
		{
			Buffer->SetRecordStore({});
			Buffer->SetOnReset(nullptr);
			if (GEditor && GEditor->Trans == Buffer)
			{
				// A span still has it installed, so its override ends the
				// transaction and drops the last reference. Until a collection
				// takes it, handles copied into tool call contexts still
				// resolve, and a later span can reinstall it and record into no
				// store.
				Capture->Buffer.Reset();
			}
			else
			{
				// Handles handed out by GetCaptureBuffer were copied into tool
				// call contexts, so a released buffer stops resolving here
				// rather than lingering until a collection. Any transaction
				// left on it is left too: Cancel acts on GUndo, and nothing
				// here can prove GUndo is this buffer's rather than whoever
				// displaced it.
				Capture->Buffer.Reset();
				Buffer->MarkAsGarbage();
			}
		}
		return MoveTemp(Capture->Store);
	}

	// TODO: a record blocked by these captures is never restored, so the edit
	// being rejected stays applied for good, whichever entry or capturing call
	// holds the later capture.
	FAgentHeldCaptures FAgentUndoManager::CollectHeldCaptures()
	{
		FAgentHeldCaptures HeldCaptures;
		for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
		{
			Entry->Records->AppendHeldCaptures(HeldCaptures);
		}
		// A capturing call may still be editing objects the restore would touch,
		// so what it has taken so far counts as held.
		FlushCapturingCallsCreations();
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			if (Pair.Value->Store)
			{
				Pair.Value->Store->AppendHeldCaptures(HeldCaptures);
			}
		}
		return HeldCaptures;
	}

	void FAgentUndoManager::BlockRestoresOverKeptWork(const FAgentUndoRecordStore& Kept)
	{
		FAgentHeldCaptures KeptCaptures;
		Kept.AppendHeldCaptures(KeptCaptures);
		for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
		{
			Entry->Records->BlockSupersededRestores(KeptCaptures);
		}
		// A capturing call's creations have no record to block until flushed,
		// and its later abort would otherwise destroy what the kept work edited.
		FlushCapturingCallsCreations();
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			if (Pair.Value->Store)
			{
				Pair.Value->Store->BlockSupersededRestores(KeptCaptures);
			}
		}
	}

	void FAgentUndoManager::FlushCapturingCallsCreations()
	{
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			const TUniquePtr<FToolCallCapture>& Capture = Pair.Value;
			// Flushing early is what closing would do, and the tracker empties
			// itself, so the flush at close still sees only what came later.
			if (Capture->Tracker && Capture->Store)
			{
				Capture->Tracker->FlushTo(*Capture->Store);
			}
		}
	}

	void FAgentUndoManager::EnforceQueueBudget()
	{
		SIZE_T TotalBytes = 0;
		for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
		{
			TotalBytes += Entry->Records->GetApproximateSizeBytes();
		}
		TArray<FString> AffectedConversations;
		// Never evict the newest entry: dropping the change just committed
		// would silently turn its reject into a no-op. The budget still bounds
		// steady state - an oversized entry is evicted by the next commit.
		while (TotalBytes > MaxQueuedBytes && Entries.Num() > 1)
		{
			UE_LOGF(LogAIAssistant, Log,
				"Agent undo: dropping the oldest entry ('%ls') to stay within the %llu MB budget",
				*Entries[0]->ToolCallName,
				static_cast<uint64>(MaxQueuedBytes / (1024 * 1024)));
			TUniquePtr<FAgentUndoEntry> Evicted = MoveTemp(Entries[0]);
			Entries.RemoveAt(0);
			TotalBytes -= Evicted->Records->GetApproximateSizeBytes();
			AffectedConversations.AddUnique(Evicted->ConversationId);
			// Eviction keeps the entry's changes for good, as DropConversation does.
			BlockRestoresOverKeptWork(*Evicted->Records);
		}
		if (TotalBytes > MaxQueuedBytes && !Entries.IsEmpty())
		{
			UE_LOGF(LogAIAssistant, Warning,
				"Agent undo: the newest entry ('%ls', %llu bytes) alone exceeds the %llu MB "
				"budget; keeping it so the tool call can still be rejected",
				*Entries.Last()->ToolCallName,
				static_cast<uint64>(Entries.Last()->Records->GetApproximateSizeBytes()),
				static_cast<uint64>(MaxQueuedBytes / (1024 * 1024)));
		}
		NotifyEntriesChanged(AffectedConversations);
	}

	void FAgentUndoManager::DropHoldersOfObjectsWithin(const UObject& Outer, const FString& Reason)
	{
		check(IsInGameThread());

		// A creation still waiting in a tracker is invisible to its store's check.
		FlushCapturingCallsCreations();
		TArray<FString> HoldingCallIds;
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			if (Pair.Value->Store && Pair.Value->Store->HoldsAnyObjectWithin(Outer))
			{
				HoldingCallIds.Add(Pair.Key);
			}
		}
		for (const FString& CallId : HoldingCallIds)
		{
			UE_LOGF(LogAIAssistant, Warning,
				"Agent undo: discarding the capture for tool call '%ls' (%ls); "
				"its changes can no longer be rolled back",
				*ToolCallCaptures[CallId]->ToolCallName, *Reason);
			const TSharedPtr<FAgentUndoRecordStore> Store = CloseToolCall(CallId);
			if (Store)
			{
				BlockRestoresOverKeptWork(*Store);
			}
		}

		TArray<TUniquePtr<FAgentUndoEntry>> DroppedEntries;
		for (int32 EntryIndex = Entries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			if (Entries[EntryIndex]->Records->HoldsAnyObjectWithin(Outer))
			{
				DroppedEntries.Add(MoveTemp(Entries[EntryIndex]));
				Entries.RemoveAt(EntryIndex);
			}
		}
		if (DroppedEntries.IsEmpty())
		{
			return;
		}
		UE_LOGF(LogAIAssistant, Log,
			"Agent undo: dropping %d queued entr%ls (%ls)",
			DroppedEntries.Num(), DroppedEntries.Num() == 1 ? TEXT("y") : TEXT("ies"), *Reason);
		TArray<FString> AffectedConversations;
		for (const TUniquePtr<FAgentUndoEntry>& Entry : DroppedEntries)
		{
			BlockRestoresOverKeptWork(*Entry->Records);
			AffectedConversations.AddUnique(Entry->ConversationId);
		}
		NotifyEntriesChanged(AffectedConversations);
	}

	void FAgentUndoManager::DropToolCallRecordsSoFar(const FString& ToolCallId)
	{
		check(IsInGameThread());
		const TUniquePtr<FToolCallCapture>* Found = ToolCallCaptures.Find(ToolCallId);
		if (!Found || !(*Found)->Store)
		{
			return;
		}
		FToolCallCapture& Capture = **Found;
		if (Capture.Tracker)
		{
			Capture.Tracker->FlushTo(*Capture.Store);
		}
		if (Capture.Store->IsEmpty())
		{
			return;
		}
		UE_LOGF(LogAIAssistant, Warning, "Agent undo: the editor reset undo during tool call '%ls', so its changes so far can no longer be rolled back", *Capture.ToolCallName);
		BlockRestoresOverKeptWork(*Capture.Store);
		Capture.Store->Reset();
	}

	void FAgentUndoManager::NotifyEntriesChanged(const TArray<FString>& ConversationIds)
	{
		if (OnEntriesChanged && !ConversationIds.IsEmpty())
		{
			OnEntriesChanged(ConversationIds);
		}
	}

	void FAgentUndoManager::HandleObjectsReinstanced(
		const TMap<UObject*, UObject*>& OldToNewInstances)
	{
		// Mirrors UTransBuffer::OnObjectsReinstanced: skip loading-thread
		// callbacks; loaded objects cannot be in a live capture.
		if (!IsInGameThread() || OldToNewInstances.IsEmpty())
		{
			return;
		}

		int32 NumRemapped = 0;
		for (const TPair<FString, TUniquePtr<FToolCallCapture>>& Pair : ToolCallCaptures)
		{
			const TUniquePtr<FToolCallCapture>& Capture = Pair.Value;
			if (Capture->Store)
			{
				NumRemapped += Capture->Store->RemapReinstancedObjects(OldToNewInstances);
			}
			if (Capture->Tracker)
			{
				Capture->Tracker->HandleObjectsReinstanced(OldToNewInstances);
			}
		}
		for (const TUniquePtr<FAgentUndoEntry>& Entry : Entries)
		{
			NumRemapped += Entry->Records->RemapReinstancedObjects(OldToNewInstances);
		}
		if (NumRemapped > 0)
		{
			UE_LOGF(LogAIAssistant, Verbose,
				"Agent undo: remapped %d record(s) to reinstanced objects", NumRemapped);
		}
	}

	void FAgentUndoManager::HandlePreBeginPIE(const bool bIsSimulating)
	{
		DropAll(TEXT("PIE is starting"));
	}

	void FAgentUndoManager::HandlePrepareToCleanse(UObject* Object)
	{
		// Broadcast before the old world is destroyed and garbage collected, so
		// the records must let go of it here: MapChange fires only after the new
		// map has loaded, past the engine's world-leak check.
		if (Object && Object->IsA<UWorld>())
		{
			DropAll(TEXT("the editor is cleansing the outgoing world"));
		}
		// Removing a single sublevel, as committing a Level Instance edit does,
		// leaves the edited world in place, but the world in the level's own
		// package goes through the same leak check, so whatever keeps anything
		// inside it alive has to let go.
		else if (const ULevel* Level = Cast<ULevel>(Object))
		{
			if (const UWorld* LevelWorld = Level->GetTypedOuter<UWorld>())
			{
				DropHoldersOfObjectsWithin(
					*LevelWorld, TEXT("the editor is removing a sublevel they hold objects in"));
			}
		}
	}

	void FAgentUndoManager::HandleMapChange(uint32 MapChangeFlags)
	{
		DropAll(TEXT("the map is changing"));
	}

	void FAgentUndoManager::HandleMapOpened(const FString& Filename, bool bAsTemplate)
	{
		DropAll(TEXT("a map was opened"));
	}

	void FAgentUndoManager::HandlePackageReloaded(
		EPackageReloadPhase Phase, FPackageReloadedEvent* Event)
	{
		if (Phase == EPackageReloadPhase::PostPackageFixup)
		{
			DropAll(TEXT("a package was reloaded"));
		}
	}

} // namespace UE::AIAssistant
