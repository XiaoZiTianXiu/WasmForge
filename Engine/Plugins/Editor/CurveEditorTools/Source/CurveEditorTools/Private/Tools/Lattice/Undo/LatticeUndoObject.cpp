// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LatticeUndoObject.h"

#include "CurveEditor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LatticeUndoObject)

void UCurveEditorTools_LatticeUndoObject::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	Ar << Snapshot;
}

void UCurveEditorTools_LatticeUndoObject::PostEditUndo()
{
	UObject::PostEditUndo();
	OnPostEditUndo.Broadcast();
}
