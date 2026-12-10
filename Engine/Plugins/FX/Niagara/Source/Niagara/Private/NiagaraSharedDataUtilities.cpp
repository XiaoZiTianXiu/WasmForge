// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraSharedDataUtilities.h"

#include "NiagaraDataManager_StaticMesh.h"
#include "NiagaraWorldManagerImpl.h"

namespace NiagaraSharedDataUtilities
{
	FNiagaraSharedDataPtr GetOrCreateSharedData_StaticMesh(FNiagaraWorldManager* WorldMan, UStaticMeshComponent* StaticMeshComponent, TArrayView<UNiagaraComponent*> ReferencingComponents)
	{
		UNiagaraDataManager_StaticMesh& MeshDataMan = WorldMan->GetOrCreateDataManager<UNiagaraDataManager_StaticMesh>();
		FNiagaraSharedData_StaticMeshPtr SharedMeshData = MeshDataMan.GetOrCreateSharedMeshData(StaticMeshComponent);
		
		for(UNiagaraComponent* ReferencingComp : ReferencingComponents)
		{
			MeshDataMan.RegisterReferencingSystem(ReferencingComp, SharedMeshData);
		}

		//Return the shared data pointer associated with this static mesh.
		//This is valid as long as there are things referencing SharedMeshData
		return SharedMeshData;
	}
}
