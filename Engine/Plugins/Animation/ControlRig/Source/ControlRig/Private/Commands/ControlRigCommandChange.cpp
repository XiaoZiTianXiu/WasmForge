// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigCommandChange.h"

#include "CoreGlobals.h"
#include "Misc/ITransaction.h"
#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

namespace UE::ControlRig
{
void FControlRigCommandChange::StoreUndo(UObject* Object, TUniquePtr<FControlRigCommandChange> Change, const FText& Description)
{
#if WITH_EDITOR
	if (GUndo && Object && Change)
	{
		const FScopedTransaction Transaction(Description);
		GUndo->StoreUndo(Object, MoveTemp(Change));
	}
#endif
}
}
