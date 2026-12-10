// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

namespace Audio
{
	class FSimpleWaveWriter
	{
	public:
		CORE_API FSimpleWaveWriter(TUniquePtr<FArchive>&& InOutputStream, int32 InSampleRate, int32 InNumChannels, bool bInUpdateHeaderAfterEveryWrite);
		CORE_API ~FSimpleWaveWriter();

		CORE_API void Write(TArrayView<const float> InBuffer);

	private:
		void WriteHeader(int32 InSampleRate, int32 InNumChannels);
		void UpdateHeader();

		TUniquePtr<FArchive> OutputStream;
		int32 RiffSizePos = 0;
		int32 DataSizePos = 0;
		bool bUpdateHeaderAfterEveryWrite = false;
	};
}