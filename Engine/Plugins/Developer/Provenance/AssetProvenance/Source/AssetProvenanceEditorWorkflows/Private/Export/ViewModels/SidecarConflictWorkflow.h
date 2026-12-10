// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenanceEditorWorkflows
{
/**
 * Asks whether a sidecar file that already exists may be overwritten.
 *
 * Ends when Overwrite or Skip is called, which may be long after the export that started it.
 */
class FSidecarConflictWorkflow : public FNoncopyable
{
public:

	DECLARE_DELEGATE_OneParam(FOnResolved, FSidecarConflictWorkflow& /*Workflow*/);

	/** @param InOnResolved Called once, when the workflow ends. It may destroy the workflow. */
	FSidecarConflictWorkflow(FString InSidecarPath, FOnResolved InOnResolved)
		: SidecarPath(MoveTemp(InSidecarPath))
		, OnResolved(MoveTemp(InOnResolved))
	{}

	const FString& GetSidecarPath() const { return SidecarPath; }

	/** Saves the choice as the user's preference, so that future exports do not ask. Set it before choosing. */
	void SetDontAskAgain(bool bInDontAskAgain) { bDontAskAgain = bInDontAskAgain; }
	bool ShouldNotAskAgain() const { return bDontAskAgain; }

	/** Ends the workflow. Nothing may use the workflow afterwards. */
	void Overwrite() { Resolve(/*bInOverwrite*/ true); }

	/** Ends the workflow. Nothing may use the workflow afterwards. */
	void Skip() { Resolve(/*bInOverwrite*/ false); }

	bool ShouldOverwrite() const { return bOverwrite; }

private:

	const FString SidecarPath;
	const FOnResolved OnResolved;

	bool bDontAskAgain = false;
	bool bOverwrite = false;
	bool bIsResolved = false;

	void Resolve(bool bInOverwrite)
	{
		if (bIsResolved)
		{
			return;
		}

		bIsResolved = true;
		bOverwrite = bInOverwrite;

		// Last: the owner may destroy this workflow in the callback.
		OnResolved.ExecuteIfBound(*this);
	}
};
}
