// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"
#include "IO/IoStatus.h"
#include "Serialization/PackageStore.h"

class FIoChunkId;

namespace UE::IoStore
{

/**
 * An interface for exceptional scenarios.
 *
 * Note: When running in IAX development mode (-Iax.DevMode), the on-demand package store
 * and install cache backends are given higher priority than the file-based (installed
 * content) backend. This allows content that has not yet been installed via an install
 * request to be loaded by returning 'Missing' or 'UnknownChunkID'. If the chunk ID exists
 * in the 'global.umeta' file, the corresponding package and/or filename will be provided.
 *
 * Dev mode exists to detect "unsafe" loads of on-demand content (a load that did not pin
 * the chunk first, via a streamable download context or an explicit Install) and to keep a
 * development client running by falling back to the installed (file-based) copy. That
 * fallback copy is only present in development builds, which is why this is dev-only. For
 * the concepts behind safe/unsafe loads, pinning, the download context, and why an
 * unreferenced on-demand package returns NotInstalled, see OnDemandReferenceModel.md under
 * IoStore/OnDemand/Private.
 */
class IOnDemandDevelopmentExtension
{
public:
	virtual ~IOnDemandDevelopmentExtension() = default;

	/** Called when the on-demand package store finds an unreferenced package store entry
	 *
	 * Note: In shipping builds the package store will return 'NotInstalled' for packages
	 * not pinned in the on-demand install cache. This currently halts the
	 * package store traversal and affectively fails the package load request.
	 * Returning 'Missing' will let lower priority package store backends handle
	 * the request. Use 'IsInAsyncLoadingThread() || IsInParallelLoadingThread()' to only
	 * trigger calls from the LoadPackage/Async.
	 */
	virtual EPackageStoreEntryStatus GetUnreferencedPackageStoreEntryStatus(
		FName PackageName,
		const FPackageId& PackageId,
		const FPackageStoreEntry& Entry,
		bool bDevMode) = 0;
	/**
	 * Called when an unreferenced I/O store chunk is loaded via the I/O dispatcher interface.
	 * This happens when the package loader has resolved the package store entry or
	 * when requesting unstructured data via FBulkData.
	 *
	 * Note: In shipping builds the on-demand install cache will return 'NotInstalled'
	 * and fail the request when trying to load an unreferenced I/O store chunk.
	 * Return 'UnknownChunkID' to let lower priority I/O dispatcher backends handle
	 * the I/O request. 
	 */
	virtual EIoErrorCode GetUnreferencedIoChunkStatus(
		const FIoChunkId& ChunkId,
		FUtf8StringView Filename,
		FStringView PackageName,
		bool bDevMode) = 0;
};

} // namespace UE::IoStore
