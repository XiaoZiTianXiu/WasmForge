// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"

/**
 * UE 5.9: a "wait for async work" barrier for tests and agents. Before a step that reads the result of loading (a
 * screenshot, a measurement, a property check), finish what the engine still does in the background: asset compilation
 * (static and skeletal meshes, textures, ...), shader compilation and texture/mesh streaming requests. Game thread only.
 * Console: `Agent.WaitForAsyncWork [timeout seconds]` (default 300). Logs what it waited for and how long.
 */
namespace UE::AgentMode
{
	struct FAsyncWorkReport
	{
		bool bComplete = true;           // false when the time limit was reached first
		double Seconds = 0.0;
		int32 AssetsCompiled = 0;        // asset compilations outstanding at the start
		int32 ShaderJobs = 0;            // shader jobs outstanding at the start
		int32 StreamingRequestsLeft = 0; // streaming requests still in flight at the end
		ENGINE_API FString ToString() const;
	};

	ENGINE_API FAsyncWorkReport WaitForAsyncWork(double TimeoutSeconds = 300.0);
}
