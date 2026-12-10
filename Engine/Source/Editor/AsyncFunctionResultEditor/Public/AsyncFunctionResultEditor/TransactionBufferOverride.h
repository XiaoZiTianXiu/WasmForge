// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/StrongObjectPtr.h"

#include "AsyncFunctionResult/AsyncFunctionResultCaptureStep.h"

#define UE_API ASYNCFUNCTIONRESULTEDITOR_API

class UTransactor;

namespace UE::AsyncFunctionResult
{

/**
 * Redirects the editor's undo buffer at GEditor->Trans for as long as this object lives, and
 * opens a transaction on it, since a bare Modify() reaches a buffer only through GUndo.
 *
 * Nothing is installed over another override, or over a transaction open on the editor's own
 * buffer: GUndo names one transaction, so beginning a second would take it from the first and
 * never give it back.
 *
 * Also the ICaptureStep that this module's provider hands to UAsyncFunctionResult.
 *
 * Game thread only.
 */
class FTransactionBufferOverride : public ICaptureStep
{
public:
	/**
	 * Point GEditor->Trans at InOverrideBuffer, saving what was there, and begin a transaction
	 * on it. Installs nothing, and logs an error, when a different override is already
	 * installed, the editor's buffer has a transaction open, or the buffer refuses to begin.
	 * Given the buffer an installed override already holds, it installs nothing and logs
	 * nothing, since that span captures the work. IsActive() reports whether it took.
	 *
	 * @param InOverrideBuffer Buffer to install. Null leaves the editor's buffer alone.
	 */
	UE_API explicit FTransactionBufferOverride(UTransactor* InOverrideBuffer);

	/**
	 * Ends the transaction and puts the saved buffer back, if this instance installed one and
	 * still owns the redirect. Levels the work left open are ended too, so the span's records
	 * are kept and GUndo never outlives the span. Logs and abandons both when something else
	 * has taken the redirect since, since End() would then finalize a transaction this
	 * instance does not own.
	 */
	UE_API virtual ~FTransactionBufferOverride() override;

	FTransactionBufferOverride(const FTransactionBufferOverride&) = delete;
	FTransactionBufferOverride& operator=(const FTransactionBufferOverride&) = delete;

	/** @return true while this instance's redirect is installed. */
	UE_API bool IsActive() const;

private:
	/**
	 * What GEditor->Trans pointed at before this instance installed its redirect.
	 *
	 * Held strongly because the redirect leaves the editor with no reference to it.
	 */
	TStrongObjectPtr<UTransactor> SavedGlobalBuffer;

	/**
	 * What this instance installed.
	 *
	 * Held strongly for the same reason as the saved buffer: while the redirect is displaced
	 * the editor no longer references it, and this instance's transaction is still on it. The
	 * hold ends with this object, so on the displaced path - an error, since only code
	 * assigning GEditor->Trans directly can cause it - that transaction is abandoned with
	 * GUndo still naming it, and a collection of the buffer afterwards leaves GUndo
	 * dangling. Null when the install did not take.
	 */
	TStrongObjectPtr<UTransactor> InstalledBuffer;
};

} // namespace UE::AsyncFunctionResult

#undef UE_API
