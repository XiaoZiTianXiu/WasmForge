// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

typedef unsigned char uint8;
class FChunkedFixedUObjectArray;

extern uint8** GNameBlocksDebug;
extern FChunkedFixedUObjectArray* GObjectArrayForDebugVisualizers;

namespace UE
{
	namespace Core {
		struct FVisualizerDebuggingStateImpl;
		struct FVisualizerDebuggingState
		{
			const char* GuidString;
			void** Ptrs;
			FVisualizerDebuggingStateImpl* PimplData;
		};
	}
}
extern UE::Core::FVisualizerDebuggingState* GDebuggingState;
