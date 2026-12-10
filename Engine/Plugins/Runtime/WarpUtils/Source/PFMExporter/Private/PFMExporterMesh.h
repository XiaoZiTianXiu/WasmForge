// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "RHI.h"
#include "RHICommandList.h"

class FPFMExporterMesh
{
	TArray<FVector> PFMPoints;
	int DimWidth;
	int DimHeight;
public:
	FPFMExporterMesh(int Width, int Height);
	~FPFMExporterMesh();

	bool BeginExport_RenderThread(FRHICommandListImmediate& RHICmdList);
	bool FinishExport_RenderThread(FRHICommandListImmediate& RHICmdList);
	bool SaveToFile(const FString& FileName);
	
	inline bool IsValid() const 
	{ 
		return PFMPoints.Num()>0; 
	}
	inline FIntRect GetSize() const
	{
		return FIntRect(FIntPoint(0, 0), FIntPoint(DimWidth, DimHeight));
	}

	inline FTextureRHIRef GetTargetableTexture() const
	{
		return RenderTargetTexture;
	}

private:
	FTextureRHIRef RenderTargetTexture;
	FTextureRHIRef ShaderResourceTexture;
};


