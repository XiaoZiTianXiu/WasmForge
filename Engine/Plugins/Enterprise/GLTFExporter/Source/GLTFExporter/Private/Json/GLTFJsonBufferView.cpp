// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonBufferView.h"
#include "Json/GLTFJsonBuffer.h"

void FGLTFJsonBufferView::WriteObject(IGLTFJsonWriter& Writer) const
{
	if (!Name.IsEmpty())
	{
		Writer.Write(TEXT("name"), Name);
	}

	Writer.Write(TEXT("buffer"), Buffer);
	Writer.Write(TEXT("byteLength"), ByteLength);

	if (ByteOffset != 0)
	{
		Writer.Write(TEXT("byteOffset"), ByteOffset);
	}

	if (ByteStride != 0)
	{
		Writer.Write(TEXT("byteStride"), ByteStride);
	}

	if (Target != EGLTFJsonBufferTarget::None)
	{
		Writer.Write(TEXT("target"), Target);
	}
}
