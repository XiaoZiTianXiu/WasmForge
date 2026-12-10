// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Stream/C2paFileHandleStream.h"

#if WITH_C2PA

#include "GenericPlatform/GenericPlatformFile.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"

namespace UE::ProvenanceC2PA::FileHandleStreamDetail
{
static intptr_t ReadFromFile(C2paFFI::StreamContext* Context, uint8_t* Data, intptr_t Length)
{
	IFileHandle* const FileHandle = reinterpret_cast<IFileHandle*>(Context);
	if (!FileHandle || Length < 0)
	{
		return -1;
	}

	// IFileHandle::Read fails rather than truncating when asked for more than is left, so reaching the
	// end of the file has to be spelled out as a short read.
	const int64 BytesRemaining = FileHandle->Size() - FileHandle->Tell();
	const int64 BytesToRead = FMath::Min<int64>(Length, BytesRemaining);
	if (BytesToRead <= 0)
	{
		return 0;
	}

	return FileHandle->Read(Data, BytesToRead) ? static_cast<intptr_t>(BytesToRead) : -1;
}

static int64 GetAbsoluteSeekTarget(IFileHandle& FileHandle, int64 Offset, C2paFFI::C2paSeekMode Mode)
{
	static_assert(static_cast<int32>(C2paFFI::End) == 2, "C2paSeekMode gained a value; handle it below.");
	switch (Mode)
	{
	case C2paFFI::Start:   return Offset;
	case C2paFFI::Current: return FileHandle.Tell() + Offset;
	case C2paFFI::End:     return FileHandle.Size() + Offset;
	default: checkNoEntry(); return -1;
	}
}

static intptr_t SeekInFile(C2paFFI::StreamContext* Context, intptr_t Offset, C2paFFI::C2paSeekMode Mode)
{
	IFileHandle* const FileHandle = reinterpret_cast<IFileHandle*>(Context);
	if (!FileHandle)
	{
		return -1;
	}

	const int64 Target = GetAbsoluteSeekTarget(*FileHandle, Offset, Mode);
	if (Target < 0 || !FileHandle->Seek(Target))
	{
		return -1;
	}

	return static_cast<intptr_t>(Target);
}

/** Fails on a handle opened for reading, which surfaces a misuse of the stream instead of silently dropping bytes. */
static intptr_t WriteToFile(C2paFFI::StreamContext* Context, const uint8_t* Data, intptr_t Length)
{
	IFileHandle* const FileHandle = reinterpret_cast<IFileHandle*>(Context);
	if (!FileHandle || Length < 0)
	{
		return -1;
	}

	return FileHandle->Write(Data, Length) ? Length : -1;
}

static intptr_t FlushFile(C2paFFI::StreamContext* Context)
{
	IFileHandle* const FileHandle = reinterpret_cast<IFileHandle*>(Context);
	if (!FileHandle)
	{
		return -1;
	}

	FileHandle->Flush();
	return 0;
}
}

namespace UE::ProvenanceC2PA
{
TUniquePtr<FC2paFileHandleStream> FC2paFileHandleStream::Create(IFileHandle& InFileHandle)
{
	C2paFFI::C2paStream* const Stream = C2paFFI::c2pa_create_stream(
		reinterpret_cast<C2paFFI::StreamContext*>(&InFileHandle),
		&FileHandleStreamDetail::ReadFromFile,
		&FileHandleStreamDetail::SeekInFile,
		&FileHandleStreamDetail::WriteToFile,
		&FileHandleStreamDetail::FlushFile);
	if (!Stream)
	{
		return nullptr;
	}

	return MakeUnique<FC2paFileHandleStream>(Stream);
}

FC2paFileHandleStream::FC2paFileHandleStream(C2paFFI::C2paStream* InStream)
	: Stream(InStream)
{
}

FC2paFileHandleStream::~FC2paFileHandleStream()
{
	if (Stream)
	{
		C2paFFI::c2pa_release_stream(Stream);
		Stream = nullptr;
	}
}
}

#endif // WITH_C2PA
