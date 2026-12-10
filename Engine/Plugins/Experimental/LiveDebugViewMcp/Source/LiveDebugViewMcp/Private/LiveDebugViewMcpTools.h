// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

struct IModelContextProtocolTool;

namespace UE::LiveDebugView::Mcp
{

/**
 * One MCP tool per Live Debug View operation, plus debugview_help. Runs through ULiveDebugViewSubsystem::Submit (forwarded
 * to the server on a client) and waits up to ForwardedReplyWaitSeconds for the reply before returning a pending id.
 */
[[nodiscard]] TArray<TSharedRef<IModelContextProtocolTool>> MakeTools();

/** Completes every call still waiting on a server reply with an error and removes its ticker; for module shutdown. */
void CancelPendingCalls();

/** Sent to MCP clients when they connect, pointing them at debugview_help. */
[[nodiscard]] FString GetInstructions();

} // namespace UE::LiveDebugView::Mcp
