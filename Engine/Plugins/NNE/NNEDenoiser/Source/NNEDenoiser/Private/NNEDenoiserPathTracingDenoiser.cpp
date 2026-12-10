// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEDenoiserPathTracingDenoiser.h"
#include "NNEDenoiserGenericDenoiser.h"
#include "NNEDenoiserHistory.h"
#include "NNEDenoiserLog.h"
#include "SceneView.h"

namespace UE::NNEDenoiser::Private
{

using UE::Renderer::Private::IPathTracingDenoiser;

FPathTracingDenoiser::FPathTracingDenoiser(TUniquePtr<FGenericDenoiser> Denoiser) : Denoiser(MoveTemp(Denoiser))
{

}

void FPathTracingDenoiser::AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FInputs& Inputs) const
{
	TUniquePtr<FHistory> History = Denoiser->AddPasses(GraphBuilder, Inputs.ColorTex, Inputs.AlbedoTex, Inputs.NormalTex, Inputs.OutputTex, nullptr, View.GPUMask, nullptr);
	
	// note: can't store history
	check(!History.IsValid()); 
}

} // namespace UE::NNEDenoiser::Private