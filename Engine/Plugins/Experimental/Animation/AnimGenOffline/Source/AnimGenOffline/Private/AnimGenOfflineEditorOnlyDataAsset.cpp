// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineEditorOnlyDataAsset.h"

#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"

void UAnimGenOfflineEditorOnlyDataAsset::PostLoad()
{
	GetPackage()->SetPackageFlags(PKG_EditorOnly);
	Super::PostLoad();
}

void UAnimGenOfflineEditorOnlyDataAsset::PreSave(FObjectPreSaveContext SaveContext)
{
	GetPackage()->SetPackageFlags(PKG_EditorOnly);
	Super::PreSave(SaveContext);
}
