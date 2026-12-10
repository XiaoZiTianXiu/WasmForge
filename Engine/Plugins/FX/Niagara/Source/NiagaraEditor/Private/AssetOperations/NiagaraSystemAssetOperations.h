// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Misc/Guid.h"
#include "UObject/NameTypes.h"

class UNiagaraEmitter;
class UNiagaraSystem;

struct FNiagaraVariableBase;
struct FNiagaraVariant;

namespace UE::Niagara::AssetOperations
{
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEmitterRenamed, UNiagaraSystem&, FGuid);
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEmitterEnabledChanged, UNiagaraSystem&, FGuid);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnEmitterListChanged, UNiagaraSystem&);

	/**
	 * Broadcasts after a handle is added or removed, before the operation's transaction scope ends.
	 *
	 * A view model caches a raw handle pointer and an index per emitter, both of which the handle array invalidates
	 * when it grows, so a listener has to rebuild those rather than only redraw.
	 */
	FOnEmitterListChanged& OnEmitterListChanged();

	/**
	 * Repairs the overview graph, which still holds nodes for emitters that moved or no longer exist, then broadcasts
	 * OnEmitterListChanged. Every operation below calls it; a caller changing several handles suppresses it per change
	 * and calls this once when the batch is done.
	 */
	void FinishEmitterListChange(UNiagaraSystem& System);

	/** Broadcasts after the native rename setter runs, before the operation's transaction scope ends. */
	FOnEmitterRenamed& OnEmitterRenamed();

	/** Broadcasts after an enabled-state change, before the operation's transaction scope ends. */
	FOnEmitterEnabledChanged& OnEmitterEnabledChanged();

	/**
	 * Callers must detach live handle views before adding; FinishEmitterListChange rebuilds them afterward.
	 * In placeholder systems, bCreateCopy selects duplication instead of direct insertion.
	 */
	FGuid AddEmitter(UNiagaraSystem& System, UNiagaraEmitter& Emitter, FGuid EmitterVersion, bool bCreateCopy = true, bool bShouldTransact = true);

	/** Callers must detach live handle views before removal; FinishEmitterListChange rebuilds them afterward. */
	void DeleteEmitters(UNiagaraSystem& System, const TSet<FGuid>& EmitterHandleIds, bool bShouldTransact = true);

	/** False with a reason for an empty name or one matching a reserved parameter namespace, which the emitter's own parameters alias to. */
	bool ValidateEmitterName(FName Name, FText& OutError);

	/** Text entry form: also refuses text too long to become a name, before any FName is made. */
	bool ValidateEmitterNameString(const FString& Name, FText& OutError);

	/** For names picked on the caller's behalf (asset names, copied legacy names): suffixes one ValidateEmitterName refuses instead of failing. */
	FName MakeAllowedEmitterName(FName BaseName);

	/** Missing handles and unchanged values return false without a transaction or notification. */
	bool SetEmitterEnabled(UNiagaraSystem& System, const FGuid& EmitterHandleId, bool bEnabled, bool bRequestRecompile = true, bool bShouldTransact = true);

	/**
	 * Renames an emitter handle and broadcasts OnEmitterRenamed.
	 * Returns true when the native setter is invoked, even if name sanitization leaves the name unchanged.
	 * Returns false for a missing handle, a name ValidateEmitterName refuses, or a case-sensitive match to the requested name before sanitization.
	 */
	bool RenameEmitter(UNiagaraSystem& System, const FGuid& EmitterHandleId, FName NewName, bool bShouldTransact = true);

	/**
	 * Adds a stateless emitter handle, ready to author: a unique name, one spawn info, the default template and a
	 * default sprite renderer. The counterpart to AddEmitter, since an emitter is one kind or the other from the
	 * moment it is added, as it is in the System Overview.
	 * Returns the new handle's id, or an invalid guid if the requested name is refused or the handle did not register.
	 */
	FGuid AddStatelessEmitter(UNiagaraSystem& System, FName RequestedName, bool bShouldTransact = true);

	/**
	 * Duplicates a handle into a target system, preserving its mode. The two systems may be the same.
	 * Returns the new handle's id, or an invalid guid for a missing source handle, a refused requested name or a duplicate that did not register.
	 * A caller copying several handles passes bFinishListChange false and repairs the graph and notifies once when done.
	 */
	FGuid CopyEmitterHandle(UNiagaraSystem& SourceSystem, const FGuid& SourceEmitterHandleId, UNiagaraSystem& TargetSystem, FName RequestedName, bool bShouldTransact = true, bool bFinishListChange = true);

	void AddUserParameter(UNiagaraSystem& System, const FNiagaraVariableBase& UserParameter, bool bShouldTransact = true);

	/** Rejects missing parameters, mismatched data-interface classes and incorrect byte sizes before modifying the system. */
	bool SetUserParameterDefaultValue(UNiagaraSystem& System, const FNiagaraVariableBase& UserParameter, const FNiagaraVariant& DefaultValue, bool bShouldTransact = true);
}
