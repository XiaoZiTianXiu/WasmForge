// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "RenderMaterial_FX.h"
#include "Data/TiledBlob.h"

#define UE_API TEXTUREGRAPHENGINE_API

DECLARE_LOG_CATEGORY_EXTERN(LogRenderMaterial_FX_MinMax, All, All);

class Tex;
typedef std::shared_ptr<Tex>		TexPtr;

class RenderMaterial_FX_MinMax : public RenderMaterial_FX
{
private:
	
	FxMaterialPtr					SecondPassMaterial;
	BufferDescriptor				SourceDesc;
	TArray<TexPtr>					DownsampledResultTargets;		/// used for creating intermediate targets.
	
public:
	UE_API RenderMaterial_FX_MinMax(FString InName, FxMaterialPtr InMaterial, FxMaterialPtr InSecondPassMaterial);
	UE_API virtual ~RenderMaterial_FX_MinMax() override;

	UE_API virtual AsyncPrepareResult		PrepareResources(const TransformArgs& Args) override;
	UE_API virtual AsyncTransformResultPtr	Exec(const TransformArgs& Args) override;
	
	void							SetDescriptor(const BufferDescriptor& InDesc) { SourceDesc = InDesc;}
};

typedef std::shared_ptr<RenderMaterial_FX_MinMax> RenderMaterial_FX_MinMaxPtr;

#undef UE_API
