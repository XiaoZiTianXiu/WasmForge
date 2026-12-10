// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SetHighPrecisionOnMesh.h"
#include "Engine/Selection.h"
#include "Engine/StaticMesh.h"
#include "Editor.h"
#include "Components/StaticMeshComponent.h"

USetHighPrecisionOnMesh::USetHighPrecisionOnMesh()
{
	Name="Set HighPrecision";
	Tooltip=" Use HighPrecision on mesh used by selected actors";
	Category="Mesh";
	bIsTransaction=true;
}

void USetHighPrecisionOnMesh::Execute()
{
	USelection* SelectedActors = GEditor->GetSelectedActors();
	TArray<AActor*> Actors;
	TArray<UStaticMesh*> StaticMeshes;
	SelectedActors->GetSelectedObjects(Actors);
	for (AActor* Actor:Actors)
	{
		TArray<UStaticMeshComponent*> StaticMeshComponents;
		Actor->GetComponents(StaticMeshComponents);
		for (UStaticMeshComponent* StaticMeshComponent:StaticMeshComponents)
		{
			UStaticMesh* StaticMesh=StaticMeshComponent->GetStaticMesh();
			if (IsValid(StaticMesh))
			{
				StaticMeshes.Add(StaticMesh);
			}	
		}
		
	}
	for (UStaticMesh* StaticMesh:StaticMeshes)
	{
		AddObjectToTransaction(StaticMesh);
		for (int32 LODIndex = 0; LODIndex < StaticMesh->GetNumLODs(); LODIndex++)
		{
			FMeshBuildSettings& LODBuildSettings = StaticMesh->GetSourceModel(LODIndex).BuildSettings;
			LODBuildSettings.bUseHighPrecisionTangentBasis=bHighPrecisionTangent;
			LODBuildSettings.bUseFullPrecisionUVs=bHighPrecisionUV;
			StaticMesh->PostEditChange();
			StaticMesh->MarkPackageDirty();
		}
	}
	return;
}
