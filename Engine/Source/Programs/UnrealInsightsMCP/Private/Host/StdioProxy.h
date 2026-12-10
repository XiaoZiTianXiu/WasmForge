// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/**
 * Stdio proxy mode (-mcp-proxy), what an MCP client starts to share a daemon. Forwards the JSON-RPC lines
 * between stdin/stdout and the daemon of this build, and starts the daemon when none is running.
 * It answers initialize itself and does no engine initialization, so it starts at once.
 *
 * Exits when stdin reaches EOF and the daemon has answered every request sent, or when the process
 * that started it is gone. Returns the process exit code.
 */
int32 RunStdioProxy();
