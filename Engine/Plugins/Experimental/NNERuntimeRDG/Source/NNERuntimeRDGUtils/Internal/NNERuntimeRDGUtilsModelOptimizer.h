// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "NNERuntimeRDGUtilsModelOptimizerInterface.h"

namespace UE::NNERuntimeRDGUtils::Internal
{

NNERUNTIMERDGUTILS_API TUniquePtr<IModelOptimizer> CreateModelOptimizer();

} // UE::NNERuntimeRDGUtils::Internal
