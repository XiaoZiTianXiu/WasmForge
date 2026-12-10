// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Stream/C2paMemoryStream.h"

#if WITH_C2PA

#include "HAL/UnrealMemory.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"

namespace UE::ProvenanceC2PA::MemoryStreamDetail
{
static intptr_t ReadFromMemory(C2paFFI::StreamContext* Context, uint8_t* Data, intptr_t Length)
{
	FC2paMemoryStream* const MemoryStream = reinterpret_cast<FC2paMemoryStream*>(Context);
	if (!MemoryStream || Length < 0)
	{
		return -1;
	}

	// The position can sit past the end after a seek, which reads as end of stream rather than as an error.
	const FMemoryView View = MemoryStream->GetReadView();
	const int64 Position = MemoryStream->GetPosition();
	const int64 BytesToRead = FMath::Clamp<int64>(static_cast<int64>(View.GetSize()) - Position, 0, Length);
	if (BytesToRead == 0)
	{
		return 0;
	}

	FMemory::Memcpy(Data, static_cast<const uint8*>(View.GetData()) + Position, BytesToRead);
	MemoryStream->SetPosition(Position + BytesToRead);
	return static_cast<intptr_t>(BytesToRead);
}

static int64 GetAbsoluteSeekTarget(const FC2paMemoryStream& MemoryStream, int64 Offset, C2paFFI::C2paSeekMode Mode)
{
	static_assert(static_cast<int32>(C2paFFI::End) == 2, "C2paSeekMode gained a value; handle it below.");
	switch (Mode)
	{
	case C2paFFI::Start:   return Offset;
	case C2paFFI::Current: return MemoryStream.GetPosition() + Offset;
	case C2paFFI::End:     return static_cast<int64>(MemoryStream.GetReadView().GetSize()) + Offset;
	default: checkNoEntry(); return -1;
	}
}

static intptr_t SeekInMemory(C2paFFI::StreamContext* Context, intptr_t Offset, C2paFFI::C2paSeekMode Mode)
{
	FC2paMemoryStream* const MemoryStream = reinterpret_cast<FC2paMemoryStream*>(Context);
	if (!MemoryStream)
	{
		return -1;
	}

	// Position and the buffer size are always within int32 range (TArray is int32-indexed), so bounding
	// Offset the same way guarantees GetAbsoluteSeekTarget's addition below cannot overflow int64.
	if (Offset < -TNumericLimits<int32>::Max() || Offset > TNumericLimits<int32>::Max())
	{
		return -1;
	}

	// Seeking past the end is allowed, matching a file: a write there fills the gap.
	const int64 Target = GetAbsoluteSeekTarget(*MemoryStream, Offset, Mode);
	if (Target < 0 || Target > TNumericLimits<int32>::Max())
	{
		// TArray indexes with int32, so a position outside that range can never be valid here.
		return -1;
	}

	MemoryStream->SetPosition(Target);
	return static_cast<intptr_t>(Target);
}

/** Fails on a read-only stream, which surfaces a misuse of the stream instead of silently dropping bytes. */
static intptr_t WriteToMemory(C2paFFI::StreamContext* Context, const uint8_t* Data, intptr_t Length)
{
	FC2paMemoryStream* const MemoryStream = reinterpret_cast<FC2paMemoryStream*>(Context);
	TArray<uint8>* const Buffer = MemoryStream ? MemoryStream->GetWritableBuffer() : nullptr;
	if (!Buffer || Length < 0 || Length > TNumericLimits<int32>::Max())
	{
		// TArray indexes with int32, so an archive this large cannot be held here at all.
		return -1;
	}

	const int64 Position = MemoryStream->GetPosition();
	if (Position < 0 || Position > TNumericLimits<int32>::Max())
	{
		return -1;
	}

	// Position and Length are both bounded to int32 range above, so this cannot overflow int64.
	const int64 End = Position + Length;
	if (End > TNumericLimits<int32>::Max())
	{
		return -1;
	}

	if (End > Buffer->Num())
	{
		// Zeroed rather than uninitialized because a seek past the end leaves a gap the library may read back.
		Buffer->SetNumZeroed(static_cast<int32>(End));
	}

	FMemory::Memcpy(Buffer->GetData() + Position, Data, Length);
	MemoryStream->SetPosition(End);
	return Length;
}

/** Writes land in the array immediately, so there is nothing to push anywhere. */
static intptr_t FlushMemory(C2paFFI::StreamContext* Context)
{
	return Context ? 0 : -1;
}
}

namespace UE::ProvenanceC2PA
{
TUniquePtr<FC2paMemoryStream> FC2paMemoryStream::CreateForRead(FMemoryView InView)
{
	// The stream is created in the constructor, because the callbacks need the object that holds the position.
	TUniquePtr<FC2paMemoryStream> MemoryStream = MakeUnique<FC2paMemoryStream>(InView, nullptr);
	if (!MemoryStream->GetStream())
	{
		return nullptr;
	}

	return MemoryStream;
}

TUniquePtr<FC2paMemoryStream> FC2paMemoryStream::CreateForRead(const TArray<uint8>& InBuffer)
{
	return CreateForRead(MakeMemoryView(InBuffer));
}

TUniquePtr<FC2paMemoryStream> FC2paMemoryStream::CreateForWrite(TArray<uint8>& InBuffer)
{
	TUniquePtr<FC2paMemoryStream> MemoryStream = MakeUnique<FC2paMemoryStream>(FMemoryView(), &InBuffer);
	if (!MemoryStream->GetStream())
	{
		return nullptr;
	}

	return MemoryStream;
}

FC2paMemoryStream::FC2paMemoryStream(FMemoryView InView, TArray<uint8>* InWritableBuffer)
	: ReadView(InView)
	, WritableBuffer(InWritableBuffer)
	// The callbacks need the position this object keeps, so it is itself the context, unlike the file handle stream.
	, Stream(C2paFFI::c2pa_create_stream(
		reinterpret_cast<C2paFFI::StreamContext*>(this),
		&MemoryStreamDetail::ReadFromMemory,
		&MemoryStreamDetail::SeekInMemory,
		&MemoryStreamDetail::WriteToMemory,
		&MemoryStreamDetail::FlushMemory))
{
}
}

#endif // WITH_C2PA
