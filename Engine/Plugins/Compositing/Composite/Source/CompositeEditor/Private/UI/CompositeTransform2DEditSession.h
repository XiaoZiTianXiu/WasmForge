// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

#include <initializer_list>

class FScopedTransaction;
class FText;
class UCompositePassTransform2D;

/**
 * One undo unit for a Transform 2D edit. Owns property finalization and auto-key, but no Slate state.
 * Interactive sessions notify during the drag; discrete edits notify once on completion.
 * Finish is idempotent and also runs on destruction.
 */
class FCompositeTransform2DEditSession
{
public:
	/** Begin an undo transaction for the pass; interactive sessions notify listeners during the edit. */
	FCompositeTransform2DEditSession(UCompositePassTransform2D* InPass, const FText& Description, bool bInInteractive = false);

	/** Finalize any pending property changes and close the transaction. */
	~FCompositeTransform2DEditSession();

	/** Record a changed property and send an immediate notification for an interactive edit. */
	void Notify(FName PropertyName);

	/** Record each changed property, sending interactive notifications when enabled. */
	void Notify(std::initializer_list<FName> PropertyNames);

	/** Send final property notifications, request auto-keys, and close the transaction; safe to call repeatedly. */
	void Finish();

private:
	TWeakObjectPtr<UCompositePassTransform2D> Pass;
	TUniquePtr<FScopedTransaction> Transaction;
	TSet<FName> ChangedProperties;
	bool bInteractive;
};
