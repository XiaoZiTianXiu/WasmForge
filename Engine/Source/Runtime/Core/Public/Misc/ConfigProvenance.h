// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/**
 * UE 5.9: effective configuration for agent runs. When a run result is set up (Misc/RunResult.h), the process prints one
 * `UE_RUN CONFIG {...}` marker after engine init (build, command line, frame-limiter cvars, every console variable away from
 * its default with value, default and SetBy), and warns when one of a short list of command-line options (-ini:, -ExecCmds,
 * the -dpcvars tags, -cvarsini) is on the command line and this build compiles out its main parser: Shipping builds of
 * non-Server targets (Game and Client) that are not PGO-profiling builds compile out the main parser of each (other code
 * may still read -ExecCmds and the -dpcvars tags); Test applies them by default. The console command `Config.Explain <cvar>` prints
 * one variable's provenance in any build with console commands.
 */
namespace UE::ConfigProvenance
{
	namespace Private
	{
		/** RunResult's setup calls this once. */
		void Initialize();
	}
}
