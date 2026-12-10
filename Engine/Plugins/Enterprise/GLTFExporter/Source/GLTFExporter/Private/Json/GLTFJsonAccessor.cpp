// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonAccessor.h"
#include "Json/GLTFJsonBufferView.h"

void FGLTFJsonAccessor::WriteObject(IGLTFJsonWriter& Writer) const
{
	if (!Name.IsEmpty())
	{
		Writer.Write(TEXT("name"), Name);
	}

	Writer.Write(TEXT("bufferView"), BufferView);

	if (ByteOffset != 0)
	{
		Writer.Write(TEXT("byteOffset"), ByteOffset);
	}

	Writer.Write(TEXT("count"), Count);
	Writer.Write(TEXT("type"), Type);
	Writer.Write(TEXT("componentType"), ComponentType);

	if (bNormalized)
	{
		Writer.Write(TEXT("normalized"), bNormalized);
	}

	if (MinMaxLength > 0)
	{
		Writer.Write(TEXT("min"), Min, MinMaxLength);
		Writer.Write(TEXT("max"), Max, MinMaxLength);
	}
}
