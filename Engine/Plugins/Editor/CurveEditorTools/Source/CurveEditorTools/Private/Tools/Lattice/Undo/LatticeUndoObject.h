// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LatticeSnapshot.h"
#include "Delegates/Delegate.h"
#include "UObject/Object.h"
#include "LatticeUndoObject.generated.h"

/** Stores data for the purposes of undo / redo in the lattice tool. */
UCLASS()
class UCurveEditorTools_LatticeUndoObject : public UObject
{
	GENERATED_BODY()
public:

	DECLARE_MULTICAST_DELEGATE(FOnPostEditUndo);
	/** Invoked when the user has performed an undo / redo operation. You should call RestoreState. */
	FOnPostEditUndo OnPostEditUndo;

	/** Data that is undone / redone by the transaction sytem. */
	UE::CurveEditorTools::FLatticeSnapshot Snapshot;

	//~ Begin UObject Interface
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostEditUndo() override;
	//~ End UObject Interface
};
