// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace AJA
{
	namespace Private
	{
		bool IsSSE2Available();
		bool IsCorrectlyAlignedForSSE2MemCpy(const void* InDst, const void* InSrc, unsigned int InSize);
		void SSE2MemCpy(const void* InDst, const void* InSrc, unsigned int InSize);
	}
}
