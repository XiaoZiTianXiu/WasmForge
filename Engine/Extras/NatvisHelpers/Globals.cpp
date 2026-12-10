// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

typedef unsigned char uint8;
class FChunkedFixedUObjectArray;

uint8** GNameBlocksDebug = nullptr;
FChunkedFixedUObjectArray* GObjectArrayForDebugVisualizers = nullptr;

namespace UE { namespace Core { struct FVisualizerDebuggingState; } }
UE::Core::FVisualizerDebuggingState* GDebuggingState = nullptr;