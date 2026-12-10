// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "ToolsetTestLibrary.generated.h"

/// Editor helpers intended for the Python toolset automation tests. Kept off the
/// general-purpose UToolsetLibrary because these wrap universal test-teardown
/// operations (not authoring tools) that Python tests cannot reach directly.
///
/// "Test-only" is the intended usage, not an enforced restriction. This is a
/// BlueprintType UCLASS with BlueprintCallable members, so it is reachable from any
/// Blueprint or Python script in an editor build that loads ToolsetRegistryEditor.
/// The DevelopmentOnly meta only stubs out the Blueprint call site during K2
/// compilation - it does not gate the native UFUNCTION, so reflection-driven callers
/// (including unreal.ToolsetTestLibrary.reset_transaction_buffer(), the intended
/// caller) always execute the real thing. Assume anything added here can be invoked
/// by someone who is not a test, and document what it does to them.
UCLASS(MinimalAPI, BlueprintType)
class UToolsetTestLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/// Fully reset the editor transaction (undo/redo) buffer, clearing every recorded
	/// entry and releasing the transactor's references to the UObjects those
	/// transactions touched.
	///
	/// WARNING: destructive and irreversible. This discards the user's entire undo AND
	/// redo history for the session, with no confirmation and no way to recover it.
	/// It is meant for automated-test teardown, where the editor state is disposable.
	/// Do not call it from interactive tooling. To roll back a single operation and
	/// leave the rest of the history intact, use UToolsetLibrary::UndoTransaction
	/// instead - that undoes just the most recent transaction (and with its default
	/// bCanRedo=false, removes only that entry rather than the whole buffer).
	///
	/// Tests that modify assets and then delete them need this: a committed transaction
	/// keeps the modified objects referenced by the transactor (an FGCObject root), which
	/// blocks ForceDeleteObjects from unloading their package and trips an ensure during
	/// cleanup.
	UFUNCTION(BlueprintCallable, Category = "Toolset Test Library", meta = (DevelopmentOnly))
	static void ResetTransactionBuffer();
};
