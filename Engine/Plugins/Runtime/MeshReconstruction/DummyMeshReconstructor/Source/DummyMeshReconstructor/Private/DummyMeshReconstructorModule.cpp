// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DummyMeshReconstructorModule.h"
#include "BaseMeshReconstructorModule.h"
#include "Modules/ModuleManager.h"
#include "HAL/Runnable.h"
#include "HAL/PlatformProcess.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadSafeBool.h"
#include "MRMeshComponent.h"
#include "DynamicMeshBuilder.h"
#include "Containers/Queue.h"

// Thin wrapper around the running thread that does all the reconstruction.
class FDummyMeshReconstructorModule : public FBaseMeshReconstructorModule
{
};

IMPLEMENT_MODULE(FDummyMeshReconstructorModule, DummyMeshReconstructor);
