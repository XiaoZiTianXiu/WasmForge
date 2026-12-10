// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PathTracingDenoiser.h"
#include "Templates/UniquePtr.h"

namespace UE::NNEDenoiser::Private
{

class FGenericDenoiser;

using UE::Renderer::Private::IPathTracingDenoiser;

class FPathTracingDenoiser final : public IPathTracingDenoiser
{

public:
	explicit FPathTracingDenoiser(TUniquePtr<FGenericDenoiser> Denoiser);

	~FPathTracingDenoiser() = default;

	bool NeedTextureCreateExtraFlags() const override { return true; }

	void AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FInputs& Inputs) const override;

private:
	TUniquePtr<FGenericDenoiser> Denoiser;
};

} // namespace UE::NNEDenoiser::Private