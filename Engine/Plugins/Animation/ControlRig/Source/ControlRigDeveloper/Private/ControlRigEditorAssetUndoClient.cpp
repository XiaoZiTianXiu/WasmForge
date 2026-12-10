// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "ControlRigEditorAssetUndoClient.h"

#include "ControlRigEditorAsset.h"

FControlRigEditorAssetUndoClient::FControlRigEditorAssetUndoClient(
	FPrivateToken, 
	const FControlRigAssetInterfacePtr& InOwner)
	: WeakOwner(InOwner)
{}

void FControlRigEditorAssetUndoClient::PostUndo(bool bSuccess)
{
	if (WeakOwner.IsValid())
	{
		WeakOwner->GetModularRigModel().PatchModelsOnLoad();
	}
}

void FControlRigEditorAssetUndoClient::PostRedo(bool bSuccess)
{
	// Same as PostUndo 
	PostUndo(bSuccess);
}

#endif // WITH_EDITOR
