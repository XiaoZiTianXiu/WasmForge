// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::PixelStreaming2
{
	/**
	 * The thread. Wraps both the RunnableThread and Runnable into a single point
	 */
	class FPixelStreamingThread
	{
	public:
		FPixelStreamingThread();
		~FPixelStreamingThread();

		bool IsSleeping();

	private:
		TSharedPtr<class FRunnableThread>		  Thread;
		TSharedPtr<class FPixelStreamingRunnable> Runnable;
	};
} // namespace UE::PixelStreaming2
