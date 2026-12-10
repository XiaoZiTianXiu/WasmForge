// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeRDGUtilsModelOptimizer.h"

#include "NNERuntimeRDGUtilsModelOptimizerNNE.h"

namespace UE::NNERuntimeRDGUtils::Internal
{

TUniquePtr<IModelOptimizer> CreateModelOptimizer()
{
	return MakeUnique<Private::FModelOptimizerONNXToNNERT>();
}

} // namespace UE::NNERuntimeRDGUtils::Internal
