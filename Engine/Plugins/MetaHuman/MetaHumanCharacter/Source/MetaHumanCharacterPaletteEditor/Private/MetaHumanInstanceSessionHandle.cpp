// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanInstanceSessionHandle.h"

#include "MetaHumanEditingSessionUtils.h"
#include "MetaHumanInstanceEditingSession.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

using UE::MetaHuman::Private::SucceedOrRaiseScriptError;

UMetaHumanInstanceEditingSession* UMetaHumanInstanceSessionHandle::GetSession() const
{
	return Cast<UMetaHumanInstanceEditingSession>(GetSessionBase());
}

UMetaHumanInstance* UMetaHumanInstanceSessionHandle::GetSourceInstance() const
{
	return CheckOpen(TEXT("GetSourceInstance")) ? GetSession()->GetSourceInstance() : nullptr;
}

TValueOrError<void, FText> UMetaHumanInstanceSessionHandle::TryApplyChanges(bool bIncludeOtherClientsChanges, bool bOverwriteUndoConflict)
{
	if (!BeginEdit(TEXT("ApplyChanges")))
	{
		return MakeError(LOCTEXT("ApplyClosedHandle", "ApplyChanges: the session handle is closed."));
	}
	TValueOrError<void, FText> Check = CheckOtherClientsChanges(bIncludeOtherClientsChanges, LOCTEXT("ApplyOperation", "ApplyChanges"));
	if (Check.HasError())
	{
		return Check;
	}
	return GetSession()->TryApplyChanges(bOverwriteUndoConflict);
}

TValueOrError<void, FText> UMetaHumanInstanceSessionHandle::TryDiscardChanges(bool bIncludeOtherClientsChanges)
{
	if (!BeginEdit(TEXT("DiscardChanges")))
	{
		return MakeError(LOCTEXT("DiscardClosedHandle", "DiscardChanges: the session handle is closed."));
	}
	TValueOrError<void, FText> Check = CheckOtherClientsChanges(bIncludeOtherClientsChanges, LOCTEXT("DiscardOperation", "DiscardChanges"));
	if (Check.HasError())
	{
		return Check;
	}
	return GetSession()->TryDiscardChanges();
}

bool UMetaHumanInstanceSessionHandle::ApplyChanges(bool bIncludeOtherClientsChanges, bool bOverwriteUndoConflict)
{
	if (!CheckOpen(TEXT("ApplyChanges")))
	{
		return false;
	}
	return SucceedOrRaiseScriptError(TryApplyChanges(bIncludeOtherClientsChanges, bOverwriteUndoConflict));
}

bool UMetaHumanInstanceSessionHandle::DiscardChanges(bool bIncludeOtherClientsChanges)
{
	if (!CheckOpen(TEXT("DiscardChanges")))
	{
		return false;
	}
	return SucceedOrRaiseScriptError(TryDiscardChanges(bIncludeOtherClientsChanges));
}

bool UMetaHumanInstanceSessionHandle::ReplaceSlotSelections(const TArray<FMetaHumanPipelineSlotSelection>& NewSelections)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("ReplaceSlotSelections"), Transaction) && GetSession()->ReplaceSlotSelections(NewSelections);
}

#undef LOCTEXT_NAMESPACE
