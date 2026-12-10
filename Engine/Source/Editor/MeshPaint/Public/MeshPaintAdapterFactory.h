// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "HAL/Platform.h"
#include "MeshPaintModule.h"
#include "Templates/SharedPointer.h"

#define UE_API MESHPAINT_API

class FReferenceCollector;
class IMeshPaintGeometryAdapterFactory;
class UMeshComponent;

class FMeshPaintAdapterFactory
{
public:
	static UE_API TArray<TSharedPtr<IMeshPaintGeometryAdapterFactory>> FactoryList;

public:
	static UE_API TSharedPtr<class IMeshPaintGeometryAdapter> CreateAdapterForMesh(UMeshComponent* InComponent, int32 InPaintingMeshLODIndex);
	static UE_API void InitializeAdapterGlobals();
	static UE_API void AddReferencedObjectsGlobals(FReferenceCollector& Collector);
	static UE_API void CleanupGlobals();
};

#undef UE_API
