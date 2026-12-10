// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "EditorSubsystem.h"
#include "TmvMediaResidency.h"
#include "UObject/ObjectMacros.h"

#include "TmvMediaResidencyEditorSubsystem.generated.h"

class UMediaTexture;

/**
 * Tile residency of TMV's virtualized mip buffers, and the TMV Media Texture Viewer that shows it.
 *
 * A virtualized mip buffer holds the decoded tiles of one mip level of one frame in fewer slots than the mip has
 * tiles. With the shared tile pool (r.TmvMedia.UseSharedTilePool 1, the default), the mip buffers of one tile format
 * take their slots from one pool, each as a pool owner.
 */
UCLASS()
class UTmvMediaResidencyEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Every virtualized mip buffer in a shared tile pool, by frame and then mip level. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	TArray<FTmvMediaMipBufferInfo> ListMipBuffers() const;

	/** Every shared tile pool, without its slots. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	TArray<FTmvMediaTilePoolInfo> ListTilePools() const;

	/** A shared tile pool with its slots. Raises if there is no pool with this id. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	FTmvMediaTilePoolInfo GetTilePool(int64 PoolId) const;

	/** How the slots of a mip buffer's shared tile pool divide up. Raises if there is no such buffer. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	FTmvMediaMipBufferOccupancy GetMipBufferOccupancy(int64 BufferId) const;

	/** Opens the TMV Media Texture Viewer, or brings it to the front, showing MediaTexture if it isn't null. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	void OpenTextureViewer(UMediaTexture* MediaTexture);

	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	void CloseTextureViewer();

	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	bool IsTextureViewerOpen() const;

	/** The texture the viewer shows. Raises if the viewer isn't open. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	UMediaTexture* GetTextureViewerTexture() const;
};
