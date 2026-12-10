// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace Audio
{
	/** Interface representing an item of audio rendering work that can be scheduled as part
	of an AudioMixerDevice's rendering pass.
	*/
	struct IAudioMixerRenderStep
	{
		virtual ~IAudioMixerRenderStep() = default;

		/* Do the work associated with this render step. */
		virtual void DoRenderStep() = 0;

		/* Get a name for this render step to display for debugging purposes. */
		virtual const TCHAR* GetRenderStepName() = 0;
	};

}
