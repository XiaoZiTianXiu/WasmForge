// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "CoreMinimal.h"

namespace UE::NNERuntimeRDG::Private { class FTensor; }

namespace UE::NNERuntimeRDG::Private::CPUHelper::Transpose
{
	bool NNERUNTIMERDG_API Apply(const FTensor& DataTensor, TConstArrayView<int32> Perms, FTensor& OutputTensor);
	bool NNERUNTIMERDG_API TransposePreparedData(FTensor& Tensor, TConstArrayView<int32> Perms);

} // UE::NNERuntimeRDG::Private::CPUHelper::Transpose