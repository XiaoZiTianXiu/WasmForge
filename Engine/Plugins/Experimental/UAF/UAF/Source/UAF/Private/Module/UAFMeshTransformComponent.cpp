// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/UAFMeshTransformComponent.h"

#include "Module/AnimNextModuleInstance.h"
#include "RigVMCore/RigVMWorldTransformDataSource.h"
#include "UObject/GarbageCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFMeshTransformComponent)

void FUAFMeshTransformComponent::SetMeshTransform(const FTransform& InMeshTransform)
{
	MeshTransform = InMeshTransform;
	bHasMeshTransform = true;
	if (WorldTransformDataSource)
	{
		WorldTransformDataSource->SetWorldTransform(MeshTransform);
	}
}

URigVMWorldTransformDataSource* FUAFMeshTransformComponent::GetWorldTransformDataSource()
{
	if (WorldTransformDataSource == nullptr)
	{
		UObject* HostObject = GetModuleInstance().GetObject();
		UObject* Outer = HostObject ? HostObject : (UObject*)GetTransientPackage();
		// Rigs ask for this from a System event on a worker, and an object made there must not keep the Async flag, which would
		// keep it, and the host and world it references, from ever being collected
		FGCScopeGuard GCGuard;
		WorldTransformDataSource = NewObject<URigVMWorldTransformDataSource>(Outer);
		WorldTransformDataSource->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);
		WorldTransformDataSource->SetWorldTransform(MeshTransform);
	}
	return WorldTransformDataSource;
}
