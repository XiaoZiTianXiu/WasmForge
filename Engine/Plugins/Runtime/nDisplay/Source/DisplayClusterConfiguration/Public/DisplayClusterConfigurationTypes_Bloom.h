// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UObject/ObjectMacros.h"

#include "DisplayClusterConfigurationTypes_Media.h"

#include "DisplayClusterConfigurationTypes_Bloom.generated.h"

class UMediaSource;


/** How the bloom map is encoded to travel from the map node to the render nodes. */
UENUM(BlueprintType)
enum class EDisplayClusterConfigurationBloomMapEncoding : uint8
{
	/** 10-bit RGB with the PQ curve, which any 10-bit video path carries. Values above 10000 times the transport exposure's white clip. */
	PQ UMETA(DisplayName = "PQ (10-bit)"),

	/** 16-bit float RGBA, unclipped. Needs a path that carries float: Shared Memory Media, or Rivermax set to its 16-bit float pixel format. */
	Linear UMETA(DisplayName = "Linear (16-bit float)"),
};


/**
 * The media an ICVFX camera's seamless bloom map travels by, when Stage Settings > Bloom Settings > Inner Frustum is on:
 * the map nodes that render the map at the camera's eye and send it, and the render nodes of the camera's inner frustum
 * that receive it. A render node of the inner frustum that receives none renders the camera's map itself.
 */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfiguration_BloomCameraMap
{
	GENERATED_BODY()

public:
	/**
	 * Map nodes, with the media output each sends the camera's map through. One map node can send several cameras' maps.
	 * Leave each output's Capture Synchronization empty: a bloom map takes no part in media synchronization.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom Map", meta = (DisplayName = "Map Node Media Outputs"))
	TArray<FDisplayClusterConfigurationMediaOutputGroup> MediaOutputGroups;

	/** Render nodes of the camera's inner frustum or its tiles, with the media source each receives the camera's map from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom Map", meta = (DisplayName = "Render Node Media Inputs"))
	TArray<FDisplayClusterConfigurationMediaInputGroup> MediaInputGroups;

public:
	/** Returns the media outputs the node sends the camera's map through, empty if the node does not send it. */
	TArray<FDisplayClusterConfigurationMediaOutputGroup> GetMapMediaOutputGroups(const FString& InClusterNodeId) const;

	/** Returns the media source the node receives the camera's map from, or nullptr if it receives none. */
	UMediaSource* GetMapMediaSource(const FString& InClusterNodeId) const;
};


/**
 * Bloom on the outer viewports, and optionally on the inner frustum, that is the same in every viewport and on every
 * cluster node, so a light's glow crosses viewport edges without a seam.
 *
 * Each outer viewport of the bloom's ViewPoint blurs its own image for the narrow bloom stages and reads the wide stages
 * from a map of the light around that ViewPoint's eye, which every viewport shares. On a cluster, a map node renders the
 * map and sends it to the render nodes over media; it arrives one frame late. A node that receives no map, and the editor
 * preview, render the map themselves. With Inner Frustum, each ICVFX camera's inner frustum and its tiles do the same
 * with a map at the camera's eye. Convolution bloom convolves the map with the whole kernel, and each view's own image
 * with the kernel's detail near its center.
 *
 * Bloom sizes are measured against the ViewPoint's frame (its Source Camera's field of view, or 90 degrees without one)
 * rather than each viewport's, and on the inner frustum against its camera's lens. Outer viewports assigned another
 * ViewPoint, viewports rendered on a GPU other than the first, and the inner frustum without Inner Frustum keep the
 * engine's bloom, as does a view until its first map arrives.
 */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfiguration_BloomSettings
{
	GENERATED_BODY()

public:
	/**
	 * Replace the engine's bloom on the outer viewports with one that crosses viewport and node edges without a seam.
	 * Those viewports lose the engine's lens flares and bloom dirt mask, which the engine draws only with its own bloom.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (DisplayName = "Enable Seamless Bloom"))
	bool bEnabled = false;

	/**
	 * ViewPoint whose outer viewports get this bloom; the map is rendered at its eye. Outer viewports assigned another
	 * ViewPoint keep the engine's bloom. Empty uses the root actor's default ViewPoint.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (DisplayName = "ViewPoint", EditCondition = "bEnabled"))
	FString ViewPoint;

	/**
	 * Face size of the map of light around the ViewPoint, and of each camera's map with Inner Frustum, rounded up to a
	 * power of two. Bloom stages wider than about two of its texels read from it; narrower stages blur each viewport's
	 * own image and need the viewport's overscan to reach past its edges. A tiled inner frustum stays seamless at 256 with
	 * 10% tile overscan down to a camera field of view of about 27 degrees across (a 50 mm lens on a Super 35 sensor); a
	 * narrower one needs 512 or more tile overscan.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (ClampMin = 16, ClampMax = 512, EditCondition = "bEnabled"))
	int32 MapSize = 256;

	/**
	 * Face size of the cube rendered for the map, rounded up to a power of two and at least Map Size. Above Map Size it
	 * supersamples: each map texel averages (Capture Size / Map Size)^2 capture texels, so a light smaller than a map
	 * texel keeps its glow steady. A light smaller than a capture texel gets its energy only to within about a quarter at
	 * 512, which shows in Convolution bloom around small, bright lights; 1024 brings that to about a twentieth, at a higher
	 * capture cost.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (ClampMin = 16, ClampMax = 2048, EditCondition = "bEnabled"))
	int32 CaptureSize = 512;

	/**
	 * Turn the cube by a fraction of a capture texel each frame and use the average of the last Temporal Frames, so a
	 * light smaller than a capture texel keeps its glow steady at little cost. A moving light's glow trails it by about
	 * half that many frames.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (DisplayName = "Temporal Anti-Aliasing", EditCondition = "bEnabled"))
	bool bTemporalAntiAliasing = true;

	/** Frames Temporal Anti-Aliasing averages, each with its own turn of the cube. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (ClampMin = 2, ClampMax = 32, EditCondition = "bEnabled && bTemporalAntiAliasing"))
	int32 TemporalFrames = 16;

	/**
	 * Also give the inner frustum of each ICVFX camera, and its tiles, this bloom, sized against the camera's lens. Its wide
	 * stages, or the convolution's coarse glare, read from a map at the camera's eye, made with the settings above and sent
	 * by a map node over the media set in the camera's Bloom Map. A render node of the inner frustum that receives none renders the map itself, a cube capture
	 * per camera every frame. A camera whose eye is at the ViewPoint's reads the ViewPoint's map at no extra cost, unless
	 * the Outer Viewport Hide List or the camera's own hide list has entries.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (DisplayName = "Inner Frustum", EditCondition = "bEnabled"))
	bool bInnerFrustum = false;

	/** How the map is encoded for media. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (EditCondition = "bEnabled"))
	EDisplayClusterConfigurationBloomMapEncoding Encoding = EDisplayClusterConfigurationBloomMapEncoding::PQ;

	/**
	 * Exposure (EV100) the map is sent at: scene values are divided by 1.2 x 2^EV100 before encoding and multiplied back
	 * on arrival. Set it near the stage's exposure; PQ then carries values up to 10000 times an exposed white of 1.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (ClampMin = -20, ClampMax = 40, UIMin = -5, UIMax = 20, EditCondition = "bEnabled"))
	float TransportExposure = 0.f;

	/**
	 * Map nodes, with the media output each sends the map through. Use a headless cluster node with no viewports, for
	 * example a second node on a spare GPU of a render machine: a map node with outer viewports renders the map a second
	 * time for them, a frame ahead of the render nodes. Leave each output's Capture Synchronization empty: a bloom map
	 * takes no part in media synchronization.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (DisplayName = "Map Node Media Outputs", EditCondition = "bEnabled"))
	TArray<FDisplayClusterConfigurationMediaOutputGroup> MediaOutputGroups;

	/** Render nodes, with the media source each receives the map from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bloom", meta = (DisplayName = "Render Node Media Inputs", EditCondition = "bEnabled"))
	TArray<FDisplayClusterConfigurationMediaInputGroup> MediaInputGroups;

public:
	/** Returns the media outputs the node sends the map through, empty if the node is not a map node. */
	TArray<FDisplayClusterConfigurationMediaOutputGroup> GetMapMediaOutputGroups(const FString& InClusterNodeId) const;

	/** Returns the media source the node receives the map from, or nullptr if it receives none. */
	UMediaSource* GetMapMediaSource(const FString& InClusterNodeId) const;

	/** Returns the face size of the map: Map Size as a power of two. */
	int32 GetMapSize() const;

	/** Returns the face size of the capture: Capture Size as a power of two, and no smaller than the map. */
	int32 GetCaptureSize() const;

	/** Returns how many frames the map averages: Temporal Frames, or 1 without Temporal Anti-Aliasing. */
	int32 GetTemporalFrames() const;

	/** Returns the scale applied to scene values before encoding. */
	float GetTransportScale() const;
};
