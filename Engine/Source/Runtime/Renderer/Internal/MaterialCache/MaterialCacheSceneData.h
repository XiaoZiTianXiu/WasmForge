// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MaterialCacheRenderer.h"
#include "RendererInterface.h"

static constexpr uint32 ABufferPageIndexNotProduced = UINT32_MAX;

struct FMaterialCachePendingPageEntry
{
	/** Page to be produced */
	FMaterialCachePageEntry Page;

	/** Lazy allocated A-Buffer index */
	uint32 ABufferPageIndex = ABufferPageIndexNotProduced;
};

struct FMaterialCachePendingEntry
{
	/** General setup for the page */
	FMaterialCacheSetup Setup;

	/** All pages pending producing */
	TArray<FMaterialCachePendingPageEntry, SceneRenderingAllocator> Pages;
};

struct FMaterialCachePendingTagBucket
{
	/** Tag being rendered */
	FMaterialCacheTagLayout TagLayout;

	/** All entries for the given tag */
	TArray<FMaterialCachePendingEntry, SceneRenderingAllocator> PendingEntries;
};
