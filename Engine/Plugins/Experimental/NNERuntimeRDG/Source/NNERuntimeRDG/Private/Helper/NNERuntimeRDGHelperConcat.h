// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "CoreMinimal.h"
#include "NNERuntimeRDGTensor.h"

namespace UE::NNERuntimeRDG::Private::CPUHelper::Concat
{
	void NNERUNTIMERDG_API Apply(TConstArrayView<FTensorRef> InputTensors, FTensor& OutputTensor, int32 Axis);

} // UE::NNERuntimeRDG::Private::CPUHelper::Concat