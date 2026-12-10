// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

class IFileHandle;

namespace UE::ProvenanceC2PA
{
/**
 * A C2paStream that reads and writes through a file handle owned by someone else, so the library goes through
 * Unreal's file system rather than its own.
 *
 * The handle must outlive the stream: every callback reaches straight through to it.
 */
class FC2paFileHandleStream : public FNoncopyable
{
public:

	/** @return The stream, or null if the library refused to create one. */
	static TUniquePtr<FC2paFileHandleStream> Create(IFileHandle& InFileHandle);

	explicit FC2paFileHandleStream(C2paFFI::C2paStream* InStream);
	~FC2paFileHandleStream();

	C2paFFI::C2paStream* GetStream() const { return Stream; }

private:

	C2paFFI::C2paStream* Stream = nullptr;
};
}

#endif // WITH_C2PA
