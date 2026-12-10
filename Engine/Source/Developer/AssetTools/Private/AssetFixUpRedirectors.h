// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"

struct FRedirectorRefs;
enum class ERedirectFixupMode;
class UObjectRedirector;

class FAssetFixUpRedirectors : public TSharedFromThis<FAssetFixUpRedirectors>
{
public:
	/**
	 * Fix up references to the specified redirectors.
	 * @param bCheckoutDialogPrompt indicates whether to prompt the user with files checkout dialog or silently attempt to checkout all necessary files.
	 */
	void FixupReferencers(const TArray<UObjectRedirector*>& Objects, bool bCheckoutDialogPrompt, ERedirectFixupMode FixupMode) const;

	/**
	 * Fix up references to the specified redirectors without any interactive UI, for scripted callers.
	 * @param bDeleteRedirectors Whether to delete each redirector once its references are fully fixed up.
	 * @return Unset if the fixup could not run; otherwise the redirectors that could not be fully fixed up.
	 */
	TOptional<TArray<UObjectRedirector*>> FixupReferencersForScript(const TArray<UObjectRedirector*>& Objects, bool bDeleteRedirectors) const;

	/** Returns whether redirectors are being fixed up. */
	bool IsFixupReferencersInProgress() const { return bIsFixupReferencersInProgress; }

private:

	/**
	 * Core of the fixup operation. After the referencers are rewritten and saved, ConfirmDelete decides
	 * whether to delete the fixed-up redirectors. Still shows message boxes, so headless callers must run
	 * under GIsRunningUnattendedScript to suppress them.
	 * @return Unset if the fixup could not run; otherwise the redirectors that could not be fully fixed up.
	 */
	TOptional<TArray<UObjectRedirector*>> ExecuteFixUp(TArray<TWeakObjectPtr<UObjectRedirector>> Objects, bool bCheckoutDialogPrompt, ERedirectFixupMode FixupMode, TFunctionRef<bool(const TArray<FRedirectorRefs>&, bool bCanDelete)> ConfirmDelete) const;

	/** Shows the modal redirector-update report and returns whether the user chose to delete redirectors. */
	bool ShowFixupReport(const TArray<FRedirectorRefs>& RedirectorRefsList, bool bCanDelete) const;

	mutable bool bIsFixupReferencersInProgress = false;
};
