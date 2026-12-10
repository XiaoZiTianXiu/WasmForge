// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "RHI.h"
#include "RHICommandList.h"
#include "RHIResources.h"

class IDisplayClusterRender_MeshComponentProxy;
class FDisplayClusterShaderParameters_ICVFX;
class FDisplayClusterShaderParameters_Override;
class IDisplayClusterShadersTextureUtils;

class FSceneInterface;
class FRDGBuilder;
class FRDGTexture;
class FRenderTarget;
class FSceneView;

struct FPostProcessMaterialInputs;
struct FScreenPassTexture;

struct FDisplayClusterShaderParameters_Bloom;
struct FDisplayClusterShaderParameters_GenerateMips;
struct FDisplayClusterShaderParameters_MediaPQ;
struct FDisplayClusterShaderParameters_Overlay;
struct FDisplayClusterShaderParameters_PostprocessBlur;
struct FDisplayClusterShaderParameters_TransformTexture;
struct FDisplayClusterShaderParameters_UVLightCards;
struct FDisplayClusterShaderParameters_WarpBlend;


class IDisplayClusterShaders : public IModuleInterface
{
public:
	static constexpr const TCHAR* ModuleName = TEXT("DisplayClusterShaders");

public:
	virtual ~IDisplayClusterShaders() = default;

public:
	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static inline IDisplayClusterShaders& Get()
	{
		return FModuleManager::LoadModuleChecked<IDisplayClusterShaders>(IDisplayClusterShaders::ModuleName);
	}

	/**
	 * Checks to see if this module is loaded and ready.  It is only valid to call Get() if IsAvailable() returns true.
	 *
	 * @return True if the module is loaded and ready to use
	 */
	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(IDisplayClusterShaders::ModuleName);
	}

public:
	/**
	* Render warp&blend
	*
	* @param RHICmdList      - RHI command list
	* @param InWarpBlendParameters - warp blend parameters
	*
	* @return - true if success
	*/
	virtual bool RenderWarpBlend_MPCDI(FRHICommandListImmediate& RHICmdList, const FDisplayClusterShaderParameters_WarpBlend& InWarpBlendParameters) const = 0;

	/**
	* Render ICVFX warp&blend
	*
	* @param RHICmdList            - RHI command list
	* @param InWarpBlendParameters - WarpBlend parameters
	* @param InICVFXParameters     - ICVFX parameters
	*
	* @return - true if success
	*/
	virtual bool RenderWarpBlend_ICVFX(FRHICommandListImmediate& RHICmdList, const FDisplayClusterShaderParameters_WarpBlend& InWarpBlendParameters, const FDisplayClusterShaderParameters_ICVFX& InICVFXParameters) const = 0;

	/**
	* Render UV light cards to texture that can be sampled by viewports to place light cards in UV space
	*
	* @param RHICmdList                    - RHI command list
	* @param InScene                       - The scene the light cards live in
	* @param InRenderTargetableDestTexture - Destination RTT texture
	* @param ProjectionPlaneSize           - The size of the plane the UV light cards are projected to
	*
	* @return - true if success
	*/
	UE_DEPRECATED(5.2, "Use version that takes FDisplayClusterShaderParameters_UVLightCards instead")
	virtual bool RenderPreprocess_UVLightCards(FRHICommandListImmediate& RHICmdList, FSceneInterface* InScene, FRenderTarget* InRenderTarget, float ProjectionPlaneSize, bool bRenderFinalColor) const = 0;

	/**
	* Render UV light cards to texture that can be sampled by viewports to place light cards in UV space
	*
	* @param RHICmdList                    - RHI command list
	* @param InScene                       - The scene the light cards live in
	* @param InRenderTarget                - Destination RTT texture
	* @param InParameters                  - Parameters for the render
	*
	* @return - true if success
	*/
	virtual bool RenderPreprocess_UVLightCards(FRHICommandListImmediate& RHICmdList, FSceneInterface* InScene, FRenderTarget* InRenderTarget, const FDisplayClusterShaderParameters_UVLightCards& InParameters) const = 0;

	/**
	* Render postprocess OutputRemap
	*
	* @param RHICmdList                    - RHI command list
	* @param InSourceTexture -             - Source shader resource texture
	* @param InRenderTargetableDestTexture - Destination RTT texture
	* @param MeshProxy                     - mesh for output remapping
	*
	* @return - true if success
	*/
	virtual bool RenderPostprocess_OutputRemap(FRHICommandListImmediate& RHICmdList, FRHITexture* InSourceTexture, FRHITexture* InRenderTargetableDestTexture, const IDisplayClusterRender_MeshComponentProxy& MeshProxy) const = 0;

	/**
	* Render postprocess Blur
	*
	* @param RHICmdList                    - RHI command list
	* @param InSourceTexture -             - Source shader resource texture
	* @param InRenderTargetableDestTexture - Destination RTT texture
	* @param InSettings                    - Blur pp settings
	*
	* @return - true if success
	*/
	virtual bool RenderPostprocess_Blur(FRHICommandListImmediate& RHICmdList, FRHITexture* InSourceTexture, FRHITexture* InRenderTargetableDestTexture, const FDisplayClusterShaderParameters_PostprocessBlur& InSettings) const = 0;

	/**
	* Generate Mips texture
	*
	* @param RHICmdList       - RHI command list
	* @param InOutMipsTexture - Mips textures with assigned mip0
	* @param InSettings       - mips settings
	*
	* @return - true if success
	*/
	virtual bool GenerateMips(FRHICommandListImmediate& RHICmdList, FRHITexture* InOutMipsTexture, const FDisplayClusterShaderParameters_GenerateMips& InSettings) const = 0;

	/**
	* Adds Linear-To-PQ encoding pass
	*
	* @param GraphBuilder - RDG builder
	* @param Parameters   - Conversion parameters
	*/
	virtual void AddLinearToPQPass(FRDGBuilder& GraphBuilder, const FDisplayClusterShaderParameters_MediaPQ& Parameters) const = 0;

	/**
	* Adds PQ-To-Linear decoding pass (API wrapper)
	*
	* @param GraphBuilder - RDG builder
	* @param Parameters   - Conversion parameters
	*/
	virtual void AddPQToLinearPass(FRDGBuilder& GraphBuilder, const FDisplayClusterShaderParameters_MediaPQ& Parameters) const = 0;

	/**
	* Adds overlay drawing pass
	*
	* @param GraphBuilder - RDG builder
	* @param Parameters   - Render parameters
	*/
	virtual void AddDrawOverlayPass(FRDGBuilder& GraphBuilder, const FDisplayClusterShaderParameters_Overlay& Parameters) const = 0;

	/**
	* Adds a texture transformation pass
	*
	* @param GraphBuilder - RDG builder
	* @param Parameters   - Render parameters
	*/
	virtual void AddTransformTexturePass(FRDGBuilder& GraphBuilder, const FDisplayClusterShaderParameters_TransformTexture& Parameters) const = 0;

	/**
	* Composites the frame stats (timecode and frame number) on top of the scene color, right after the tonemapper.
	* Used by FDisplayClusterViewportFrameStatsViewExtension from its post-processing pass callback.
	*
	* @param GraphBuilder    - RDG builder
	* @param View            - View being post-processed
	* @param Inputs          - Post-process material inputs, provide the scene color and the optional override output
	* @param EncodedTimecode - Timecode packed as 0xHHMMSSFF, one byte per component (hours, minutes, seconds, frames)
	*
	* @return - the output texture with the frame stats composited on top
	*/
	virtual FScreenPassTexture PostProcessPassAfterTonemap_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, uint32 EncodedTimecode) const = 0;

	/**
	* nDisplay bloom, added to the HDR scene color in place of the engine's Gaussian bloom, which the view must have off.
	* The view's bloom settings give the bloom stages' sizes, tints and threshold.
	*
	* @param GraphBuilder - RDG builder
	* @param View         - View being post-processed
	* @param Inputs       - Post-process material inputs, provide the scene color and the optional override output
	* @param InParameters - The map, and the state shared by the views of its ViewPoint
	*
	* @return - the scene color with the bloom added
	*/
	virtual FScreenPassTexture AddBloomPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FDisplayClusterShaderParameters_Bloom& InParameters) const = 0;

	/**
	* Averages a bloom map cube capture, turned back to world axes, down to the map size into one frame slot of a
	* history (a 2D array of six slices per slot, the map size per face).
	*
	* @param GraphBuilder      - RDG builder
	* @param InCaptureCube     - Cube capture of scene color without pre-exposure, at least the map size per face
	* @param InWorldToCapture  - Rotation from world directions into the capture's axes (the inverse of its jitter)
	* @param InOutHistory      - History the slot is written to
	* @param InSlot            - Frame slot to write
	*/
	virtual void AddBloomMapHistoryPass(FRDGBuilder& GraphBuilder, FRDGTexture* InCaptureCube, const FMatrix44f& InWorldToCapture, FRDGTexture* InOutHistory, int32 InSlot) const = 0;

	/**
	* Averages the first frame slots of a bloom map history and packs the six faces side by side into a 3 x 2 image for
	* media, multiplied by the transport scale. Texels of the image past the faces are left as they are.
	*
	* @param GraphBuilder      - RDG builder
	* @param InHistory         - History written by AddBloomMapHistoryPass
	* @param InNumSlots        - Frame slots to average, from the first
	* @param InTransportScale  - Scale applied to the values before they are written
	* @param OutPackedImage    - Float image at least 3 x 2 faces in size
	*/
	virtual void AddBloomMapPackPass(FRDGBuilder& GraphBuilder, FRDGTexture* InHistory, int32 InNumSlots, float InTransportScale, FRDGTexture* OutPackedImage) const = 0;

	/**
	* Averages the first frame slots of a bloom map history into a map cube, for a node's own views.
	*
	* @param GraphBuilder      - RDG builder
	* @param InHistory         - History written by AddBloomMapHistoryPass
	* @param InNumSlots        - Frame slots to average, from the first
	* @param OutMapCube        - Cube whose first mip receives the map; its size is the history's
	*/
	virtual void AddBloomMapAveragePass(FRDGBuilder& GraphBuilder, FRDGTexture* InHistory, int32 InNumSlots, FRDGTexture* OutMapCube) const = 0;

	/**
	* Rebuilds a bloom map cube from a received 3 x 2 image, dividing out the transport scale.
	*
	* @param GraphBuilder      - RDG builder
	* @param InPackedImage     - Linear image with the six faces in its top-left 3 x 2 faces
	* @param InTransportScale  - Scale the values were sent with
	* @param OutMapCube        - Cube whose first mip receives the map; its size is the face size
	*/
	virtual void AddBloomMapUnpackPass(FRDGBuilder& GraphBuilder, FRDGTexture* InPackedImage, float InTransportScale, FRDGTexture* OutMapCube) const = 0;

	/**
	* Return new instance of the resource utils.
	*
	* @param RHICmdList   - RHI API
	*/
	virtual TSharedRef<IDisplayClusterShadersTextureUtils> CreateTextureUtils_RenderThread(FRHICommandListImmediate& RHICmdList) const = 0;

	/**
	* Return new instance of the resource utils.
	* @param GraphBuilder - RDG builder
	*/
	virtual TSharedRef<IDisplayClusterShadersTextureUtils> CreateTextureUtils_RenderThread(FRDGBuilder& GraphBuilder) const = 0;
};
