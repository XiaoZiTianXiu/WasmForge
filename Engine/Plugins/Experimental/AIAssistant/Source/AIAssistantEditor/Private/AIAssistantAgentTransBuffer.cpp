// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantAgentTransBuffer.h"

#include "AIAssistantAgentCaptureTransaction.h"
#include "AIAssistantAgentUndoRecords.h"
#include "AIAssistantLog.h"

void UAIAssistantAgentTransBuffer::SetRecordStore(
	TWeakPtr<UE::AIAssistant::FAgentUndoRecordStore> InRecordStore)
{
	RecordStore = InRecordStore;
	// Transactions copy the store at Begin, so re-point the ones already begun
	// too. One of them may still be open, and without this it would keep
	// capturing into a store its call no longer owns.
	//
	// Every transaction here is one Begin created, so the cast holds: the only
	// path that adds a new one is BeginInternal, and the reinsertions that End
	// and Cancel make only put back transactions that came out of this same
	// buffer.
	for (const TSharedRef<FTransaction>& Transaction : UndoBuffer)
	{
		static_cast<UE::AIAssistant::FAgentCaptureTransaction&>(Transaction.Get())
			.SetRecordStore(InRecordStore);
	}
}

int32 UAIAssistantAgentTransBuffer::Begin(const TCHAR* SessionContext, const FText& Description)
{
	const int32 Result =
		BeginInternal<UE::AIAssistant::FAgentCaptureTransaction>(SessionContext, Description);
	// Only the outermost begin creates a transaction; wire it to the store.
	if (Result == 0 && UndoBuffer.Num() > 0)
	{
		static_cast<UE::AIAssistant::FAgentCaptureTransaction&>(UndoBuffer.Last().Get())
			.SetRecordStore(RecordStore);
	}
	return Result;
}

void UAIAssistantAgentTransBuffer::SetOnReset(TFunction<void()> InOnReset)
{
	OnReset = MoveTemp(InOnReset);
}

void UAIAssistantAgentTransBuffer::Reset(const FText& Reason)
{
	Super::Reset(Reason);
	if (OnReset)
	{
		OnReset();
	}
}

bool UAIAssistantAgentTransBuffer::Undo(bool bCanRedo)
{
	// Flip-applying captured engine records is the reinstancing crash path this
	// buffer exists to avoid; agent rollback goes through the record store.
	UE_LOGF(LogAIAssistant, Warning,
		"Agent transaction buffer: ignoring an undo request made during an agent tool call");
	return false;
}

bool UAIAssistantAgentTransBuffer::Redo()
{
	UE_LOGF(LogAIAssistant, Warning,
		"Agent transaction buffer: ignoring a redo request made during an agent tool call");
	return false;
}
