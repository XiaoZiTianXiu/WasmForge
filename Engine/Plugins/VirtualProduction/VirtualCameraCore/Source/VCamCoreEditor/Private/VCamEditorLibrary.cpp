// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VCamEditorLibrary.h"
#include "UObject/UObjectIterator.h"
#include "VCamComponent.h"

void UVCamEditorLibrary::GetAllVCamComponentsInLevel(TArray<UVCamComponent*>& VCamComponents)
{
	VCamComponents.Empty();

	// Early out if we're not running in the editor
	if (!IsInGameThread() || !GIsEditor || GEditor->PlayWorld || GIsPlayInEditorWorld)
	{
		return;
	}

	// Loop all VCamComponents which are not pending kill or CDOs
	const EObjectFlags ExcludeFlags = RF_ClassDefaultObject;
	for (TObjectIterator<UVCamComponent> It(ExcludeFlags, EInternalObjectFlags::Garbage); It; ++It)
	{
		UVCamComponent* VCamComponent = *It;
		if (IsValid(VCamComponent))
		{
			// Ensure the object lives in the editor world
			UWorld* World = VCamComponent->GetWorld();
			if (World && World->WorldType == EWorldType::Editor)
			{
				VCamComponents.Add(VCamComponent);
			}
		}
	}
}
