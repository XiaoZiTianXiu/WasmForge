// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Bundle.h"
#include "BundleCompression.h"

#define UE_API HORDE_API

/*
 * Options for configuring a bundle serializer
 */
struct FBundleOptions
{
	/** Default options value. */
	static UE_API const FBundleOptions Default;

	/** Maximum version number of bundles to write. */
	EBundleVersion MaxVersion = EBundleVersion::LatestV2;

	/** Maximum payload size fo a blob. */
	int MaxBlobSize = 10 * 1024 * 1024;

	/** Compression format to use. */
	EBundleCompressionFormat CompressionFormat = EBundleCompressionFormat::LZ4;

	/** Minimum size of a block to be compressed. */
	int MinCompressionPacketSize = 16 * 1024;

	UE_API FBundleOptions();
};

#undef UE_API
