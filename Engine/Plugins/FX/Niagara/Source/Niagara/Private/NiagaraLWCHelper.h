// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraEmitterInstance.h"

class FNiagaraDataSet;
class FNiagaraGpuComputeDispatchInterface;

namespace NiagaraLWCHelper
{
	extern void RebaseEmitters(const FVector3f& TileShift, TArrayView<FNiagaraEmitterInstanceRef> Emitters, FNiagaraGpuComputeDispatchInterface* ComputeInterface);
	extern void RebaseDataSet(const FVector3f& TileShift, FNiagaraDataSet& DataSet, uint32 iInstance);
	extern void RebaseDataSet(const FVector3f& TileShift, FNiagaraDataSet& DataSet);
}
