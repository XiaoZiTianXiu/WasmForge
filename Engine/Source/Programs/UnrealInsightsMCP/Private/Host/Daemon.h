// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/**
 * Daemon mode (-mcp-daemon, passed only by the stdio proxy that spawns it). One daemon
 * per user and build serves every stdio proxy of that build over loopback TCP, so loaded traces
 * survive the MCP client reconnecting. It shuts down once it has had no connection for
 * UNREAL_INSIGHTS_MCP_IDLE_SHUTDOWN_S seconds (default 30), and on SIGTERM/SIGINT/SIGHUP on Linux and Mac.
 * It reads that setting once, from the environment the proxy that starts it passes on, and applies it to every
 * proxy it serves. Also UNREAL_INSIGHTS_MCP_IDLE_SHUTDOWN_S is used as the time after which a conversation
 * without a client loses its trace. Unlike UNREAL_INSIGHTS_MCP_EAGER_TOOLS, it is not part of the hello.
 *
 * Expects the config system and the task graph to be initialized. Returns the process exit code.
 */
int32 RunDaemon();
