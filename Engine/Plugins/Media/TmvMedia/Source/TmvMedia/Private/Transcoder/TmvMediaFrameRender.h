// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderGraphResources.h"

class FTmvMediaGpuTextureReadback;
enum class ETmvMediaTranscodeBlendMode : uint8;
struct FTmvMediaFrameMipInfo;

/**
 * Conversion and transcoding helper functions for rendering media frames.
 */
namespace UE::TmvMedia
{
	struct FTranscodeTransformLayout;

	/** 
	 * Add a texture copy pass from source to destination for all mips.
	 * Can do basic format conversion with a simple "draw texture" pass.
	 */
	void AddCopyTexturePass(FRDGBuilder& InBuilder, FRDGTexture* InSourceTexture, FRDGTexture* InDestTarget);

	/** 
	 * Add a texture conversion pass from source to destination.
	 */
	void AddConvertTexturePass(FRDGBuilder& InBuilder, FRDGTexture* InSourceTexture, FRDGTexture* InDestTarget, const FTmvMediaFrameMipInfo& InTargetMipInfo);

	/**
	 * Add a pass drawing the source's mip 0 onto the destination's mip 0 as the layout places it.
	 * The source is read with the mips it has; the destination receives linear RGBA with straight alpha.
	 */
	void AddTransformTexturePass(FRDGBuilder& InBuilder, FRDGTexture* InSourceTexture, FRDGTexture* InDestTarget, const FTranscodeTransformLayout& InLayout);

	/**
	 * Add the passes that draw the source onto the destination as the layout places it (see AddTransformTexturePass).
	 * Scaling down reads mips made, in linear light, from the crop alone: mips of the whole source would average pixels
	 * the crop removes into its edge.
	 */
	void AddTransformTexturePasses(FRDGBuilder& InBuilder, FRDGTexture* InSourceTexture, FRDGTexture* InDestTarget, const FTranscodeTransformLayout& InLayout);

	/**
	 * Add a pass drawing an overlay over a base of the same size by a blend mode and opacity, into the destination.
	 * With bInKeepBaseAlpha, a blend over a transparent part of the base fades back to the plain overlay.
	 */
	void AddBlendTexturePass(FRDGBuilder& InBuilder, FRDGTexture* InBaseTexture, FRDGTexture* InOverlayTexture, FRDGTexture* InDestTarget,
		ETmvMediaTranscodeBlendMode InBlendMode, float InOpacity, bool bInKeepBaseAlpha);

	/**
	 * Add a texture copy pass for readback in a staging cpu buffer.
	 */
	void AddEnqueueCopyPass(FRDGBuilder& InBuilder, FTmvMediaGpuTextureReadback* InReadback, FRDGTextureRef InSourceTexture, uint32 InMipIndex);
}


