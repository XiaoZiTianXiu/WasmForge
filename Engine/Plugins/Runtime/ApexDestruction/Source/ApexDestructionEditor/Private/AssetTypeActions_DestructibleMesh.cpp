// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTypeActions_DestructibleMesh.h"
#include "DestructibleMesh.h"
//#include "ApexDestructionEditorModule.h"

#define LOCTEXT_NAMESPACE "AssetTypeActions"

UClass* FAssetTypeActions_DestructibleMesh::GetSupportedClass() const
{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	return UDestructibleMesh::StaticClass();
PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

void FAssetTypeActions_DestructibleMesh::OpenAssetEditor( const TArray<UObject*>& InObjects, TSharedPtr<IToolkitHost> EditWithinLevelEditor )
{
//	for (auto ObjIt = InObjects.CreateConstIterator(); ObjIt; ++ObjIt)
//	{
//PRAGMA_DISABLE_DEPRECATION_WARNINGS
//		auto Mesh = Cast<UDestructibleMesh>(*ObjIt);
//
//		if (Mesh != NULL)
//		{
//			FDestructibleMeshEditorModule& DestructibleMeshEditorModule = FModuleManager::LoadModuleChecked<FDestructibleMeshEditorModule>( "ApexDestructionEditor" );
//			TSharedRef< IDestructibleMeshEditor > NewDestructibleMeshEditor = DestructibleMeshEditorModule.CreateDestructibleMeshEditor( EToolkitMode::Standalone, EditWithinLevelEditor, Mesh );
//		}
//PRAGMA_ENABLE_DEPRECATION_WARNINGS
//	}
}

#undef LOCTEXT_NAMESPACE
