// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GLTFLogger.h"


struct FScriptContainerElement;

namespace GLTF
{
	class FBinaryFileReader : public FBaseLogger
	{
	public:
		FBinaryFileReader();

		bool ReadFile(FArchive& FileReader);

		void SetBuffer(TArray64<uint8>& InBuffer);

		const TArray<uint8>& GetJsonBuffer() const;

	private:
		TArray<uint8> JsonChunk;

		TArray64<uint8>* BinChunk;
	};

	inline void FBinaryFileReader::SetBuffer(TArray64<uint8>& InBuffer)
	{
		BinChunk = &InBuffer;
	}

	inline const TArray<uint8>& FBinaryFileReader::GetJsonBuffer() const
	{
		return JsonChunk;
	}
}
