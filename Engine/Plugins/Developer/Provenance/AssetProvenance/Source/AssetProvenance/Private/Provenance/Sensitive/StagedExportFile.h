// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

class IFileHandle;

namespace UE::AssetProvenance
{
/**
 * A temporary file an export signs into, so the caller's file is written only once the sensitive data the export
 * references has been committed. Deleted on destruction.
 */
class FStagedExportFile : public FNoncopyable
{
public:

	/** @return Null, logged, if the file could not be created. */
	static TUniquePtr<FStagedExportFile> Create();

	~FStagedExportFile();

	/** Open for reading and writing. */
	IFileHandle& GetHandle() const { return *Handle; }

	/** Writes everything signed into this file to InDestination, at its current position. @return False, logged, on failure. */
	bool CopyTo(IFileHandle& InDestination) const;

private:

	const FString Path;

	/** Never null until the destructor closes it. */
	TUniquePtr<IFileHandle> Handle;

	/** @param InHandle Must not be null. */
	FStagedExportFile(FString InPath, TUniquePtr<IFileHandle> InHandle);
};
}
