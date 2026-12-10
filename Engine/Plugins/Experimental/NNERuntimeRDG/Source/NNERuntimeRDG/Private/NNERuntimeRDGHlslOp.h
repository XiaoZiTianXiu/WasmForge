// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NNERuntimeRDGBase.h"

namespace UE::NNERuntimeRDG::Private::Hlsl
{
	/**
	 * Base class for all Hlsl ML operators
	 */
	struct FOperatorHlsl : public IOperatorRDG, public IPrepareOperator
	{
		virtual ~FOperatorHlsl() = default;
		virtual bool Initialize(TConstArrayView<NNE::FTensorDesc> InputTensorDescs, TConstArrayView<NNE::FTensorDesc> OutputTensorDescs, const NNERuntimeRDGData::Internal::FAttributeMap& Attributes) = 0;
		virtual void Dispatch(FRDGBuilder& GraphBuilder, TConstArrayView<FTensorRDGRef> InInputTensors, TConstArrayView<FTensorRDGRef> InOutputTensors) = 0;
		virtual void OptimizeInputsWeights(TArrayView<FTensorRDGRef> InputWeights) {};
	};

	/**
	  * HLSL ML operator registry
	*/
	typedef TOperatorRegistryRDG<FOperatorHlsl> FOperatorRegistryHlsl;

} // UE::NNERuntimeRDG::Private::Hlsl