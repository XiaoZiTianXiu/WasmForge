// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigAssetReferenceEditorLibrary.h"

#include "ControlRigRuntimeAsset.h"
#include "Editor.h"
#include "Subsystems/EditorActorSubsystem.h"

namespace
{
	UObject* ResolveAssetForActorFactory(const FControlRigAssetStrongReference& InRef)
	{
		// Class branch: UActorFactorySkeletalMesh's delegates are keyed on UControlRigBlueprint,
		// not on the generated UClass. ClassGeneratedBy is the reverse lookup; editor-only data,
		// returns null for native UControlRig subclasses (which the factory has no path for).
		if (UClass* RigClass = InRef.GetBlueprintClass())
		{
			return RigClass->ClassGeneratedBy;
		}

		if (UControlRigRuntimeAsset* RuntimeAsset = InRef.GetControlRigAsset())
		{
			return RuntimeAsset;
		}

		return nullptr;
	}
}

AActor* UControlRigAssetReferenceEditorLibrary::SpawnActorFromControlRigStrongReference(
	const FControlRigAssetStrongReference& InRef,
	bool bTransient)
{
	if (!GEditor)
	{
		return nullptr;
	}

	UObject* AssetForFactory = ResolveAssetForActorFactory(InRef);
	if (!AssetForFactory)
	{
		return nullptr;
	}

	UEditorActorSubsystem* EditorActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	if (!EditorActorSubsystem)
	{
		return nullptr;
	}

	return EditorActorSubsystem->SpawnActorFromObject(AssetForFactory, FVector::ZeroVector, FRotator::ZeroRotator, bTransient);
}

AActor* UControlRigAssetReferenceEditorLibrary::SpawnActorFromControlRigSoftReference(
	const FControlRigAssetSoftReference& InRef,
	bool bTransient)
{
	return SpawnActorFromControlRigStrongReference(InRef.LoadStrongReference(/*bForceLoad=*/true), bTransient);
}
