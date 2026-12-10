// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Memory/MemoryView.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA
{
/**
 * A C2paStream over bytes in memory, for the archives the library reads and writes as a working store rather than as a file.
 *
 * The bytes must outlive the stream: every callback reaches straight through to them.
 * Unlike a file handle, a buffer carries no read position of its own, so the stream keeps one.
 */
class FC2paMemoryStream : public FNoncopyable
{
public:

	/** @return The stream, or null if the library refused to create one. Writing to it fails. */
	static TUniquePtr<FC2paMemoryStream> CreateForRead(FMemoryView InView);
	static TUniquePtr<FC2paMemoryStream> CreateForRead(const TArray<uint8>& InBuffer);

	/** @return The stream, or null if the library refused to create one. It grows InBuffer as the library writes past its end. */
	static TUniquePtr<FC2paMemoryStream> CreateForWrite(TArray<uint8>& InBuffer);

	/**
	 * @param InView What the stream reads, when it does not write. Must outlive this object. Ignored while InWritableBuffer is set,
	 * because writing reallocates the array and would leave a view of it dangling.
	 * @param InWritableBuffer Where the library may write, and null when it may not. Writability is held as the array rather than as
	 * a flag, so that a read-only stream cannot reach a mutable array at all.
	 */
	FC2paMemoryStream(FMemoryView InView, TArray<uint8>* InWritableBuffer);

	C2paFFI::C2paStream* GetStream() const { return Stream.Get(); }

	int64 GetPosition() const { return Position; }
	void SetPosition(int64 InPosition) { Position = InPosition; }

	/** @return What the stream currently reads. Rebuilt from the writable array when there is one, which the library grows as it writes. */
	FMemoryView GetReadView() const
	{
		const TArray<uint8>* const WrittenBuffer = WritableBuffer;
		return WrittenBuffer ? MakeMemoryView(*WrittenBuffer) : ReadView;
	}
	TArray<uint8>* GetWritableBuffer() const { return WritableBuffer; }

private:

	/** Where the stream reads from on a read-only stream. Not owned. @see GetReadView */
	FMemoryView ReadView;

	/** Where the stream writes to, or null on a read-only stream. Not owned. */
	TArray<uint8>* WritableBuffer = nullptr;

	/** Where the next read or write starts. The library seeks this around, so it is not simply the buffer's end. */
	int64 Position = 0;

	struct FStreamDeleter
	{
		void operator()(C2paFFI::C2paStream* InStream) const
		{
			if (InStream)
			{
				C2paFFI::c2pa_release_stream(InStream);
			}
		}
	};
	TUniquePtr<C2paFFI::C2paStream, FStreamDeleter> Stream;
};
}

#endif // WITH_C2PA
