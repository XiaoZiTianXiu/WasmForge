// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"

#include "AsyncFunctionResultEditorLog.h"
#include "CoreGlobals.h"

#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/Transactor.h"

namespace UE::AsyncFunctionResult
{

namespace
{
	// The override holding the redirect, or null. Tracked because the redirect is a
	// single global with no record of who set it. Game thread only.
	FTransactionBufferOverride* InstalledOverride = nullptr;
}

FTransactionBufferOverride::FTransactionBufferOverride(UTransactor* InOverrideBuffer)
{
	check(IsInGameThread());

	if (!InOverrideBuffer)
	{
		return;
	}
	if (!GEditor)
	{
		UE_LOGF(LogAsyncFunctionResultEditor, Warning,
			"Transaction buffer override: a buffer was supplied but there is no editor to redirect; nothing was installed");
		return;
	}
	if (InstalledOverride && InstalledOverride->InstalledBuffer.Get() == InOverrideBuffer)
	{
		// A sub-tool inheriting its parent's buffer: the installed span already captures it.
		UE_LOGF(LogAsyncFunctionResultEditor, Verbose,
			"Transaction buffer override: this buffer is already installed by an enclosing span, which captures this work");
		return;
	}
	if (InstalledOverride)
	{
		// Installing would displace a redirect and transaction still in use, leaving them
		// unwindable only in an order neither override controls.
		UE_LOGF(LogAsyncFunctionResultEditor, Error,
			"Transaction buffer override: an override is already installed, so nothing was installed for this one and its work will not be captured. Overrides must not be nested; overlapping work gets overlapping spans instead.");
		return;
	}
	if (GEditor->Trans && GEditor->Trans->IsActive())
	{
		// The Begin below would take GUndo from that transaction, and this override's End
		// clears GUndo rather than handing it back, leaving whoever opened that transaction
		// recording into nothing. Scoped to the editor's own buffer rather than to GUndo:
		// a bare GUndo test also refuses while a transaction nobody installed holds it,
		// which would lock capture out for the rest of the session.
		UE_LOGF(LogAsyncFunctionResultEditor, Error,
			"Transaction buffer override: the editor's buffer has a transaction open, so nothing was installed and this work will not be captured.");
		return;
	}

	SavedGlobalBuffer = TStrongObjectPtr<UTransactor>(GEditor->Trans);
	InstalledBuffer = TStrongObjectPtr<UTransactor>(InOverrideBuffer);
	GEditor->Trans = InOverrideBuffer;
	InstalledOverride = this;

	// Without this the buffer records nothing: a bare Modify() reaches a buffer only
	// through GUndo, which only Begin sets. Work that opens its own nests inside this.
	const int32 ActiveCountBeforeBegin = InstalledBuffer->Begin(
		TEXT("AsyncFunctionResultCapture"),
		NSLOCTEXT("AsyncFunctionResult", "CaptureTransaction", "Async Function Result"));

	if (ActiveCountBeforeBegin == INDEX_NONE)
	{
		UE_LOGF(LogAsyncFunctionResultEditor, Error,
			"Transaction buffer override: the buffer refused to begin a transaction, so the redirect was removed and this work will not be captured.");
		GEditor->Trans = SavedGlobalBuffer.Get();
		InstalledOverride = nullptr;
		InstalledBuffer.Reset();
		SavedGlobalBuffer.Reset();
	}
}

FTransactionBufferOverride::~FTransactionBufferOverride()
{
	check(IsInGameThread());

	if (!InstalledBuffer)
	{
		return;
	}
	UTransactor* const Installed = InstalledBuffer.Get();

	// Released ahead of the early returns, so one that cannot finish uninstalling does
	// not block every later override.
	if (InstalledOverride == this)
	{
		InstalledOverride = nullptr;
	}

	if (!GEditor)
	{
		// Only editor shutdown gets here, where an unfinished transaction on a buffer
		// being torn down changes nothing.
		UE_LOGF(LogAsyncFunctionResultEditor, Log,
			"Transaction buffer override: the editor is gone, so the span was abandoned without being captured");
		return;
	}
	if (GEditor->Trans != Installed)
	{
		// Someone else owns the redirect now. End() acts on the global GUndo, which names
		// their transaction, so ending here would finalize one still being written to.
		// Ending is not safe either way round: End acts on GUndo, which names the
		// replacer's transaction if they opened one, and this override's if they did not.
		// Nothing here can tell those apart, so both are left as found. Only code
		// assigning GEditor->Trans directly reaches this, and none does.
		UE_LOGF(LogAsyncFunctionResultEditor, Error,
			"Transaction buffer override: the editor's buffer is no longer the one this override installed, so the redirect and this override's transaction were both left alone. Whoever assigned GEditor->Trans owns putting it back.");
		return;
	}

	// Above the uninstall so it runs on every path out, including the invalid-saved-buffer
	// return below.
	if (Installed->IsActive())
	{
		Installed->End();
		if (Installed->IsActive())
		{
			// Work under the span opened transaction levels it never closed. Begin nests by
			// count on one transaction, so closing the rest here keeps what the span
			// captured and clears GUndo, which only the outermost End does.
			UE_LOGF(LogAsyncFunctionResultEditor, Error,
				"Transaction buffer override: work in this span left a transaction open on the installed buffer; closing it.");
			while (Installed->IsActive())
			{
				Installed->End();
			}
		}
	}
	else
	{
		// Work under the span cancelled the transaction. Cancel takes every level at once,
		// including the one this override opened, so GUndo was cleared partway through and
		// edits after that point reached no buffer.
		UE_LOGF(LogAsyncFunctionResultEditor, Error,
			"Transaction buffer override: work in this span cancelled the transaction this span opened, so the rest of its edits were not captured.");
	}

	UTransactor* const SavedBuffer = SavedGlobalBuffer.Get();
	if (SavedBuffer && !IsValid(SavedBuffer))
	{
		// Keeping the override beats pointing the editor at a dead object.
		UE_LOGF(LogAsyncFunctionResultEditor, Error,
			"Transaction buffer override: the saved buffer was invalid, keeping the current one");
		return;
	}

	GEditor->Trans = SavedBuffer;
}

bool FTransactionBufferOverride::IsActive() const
{
	return InstalledBuffer.IsValid();
}

} // namespace UE::AsyncFunctionResult
