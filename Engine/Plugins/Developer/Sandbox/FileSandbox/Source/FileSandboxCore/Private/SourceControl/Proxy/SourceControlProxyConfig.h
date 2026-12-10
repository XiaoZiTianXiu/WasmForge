// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Types/Manager/SandboxInitArgs.h"

namespace UE::FileSandboxCore
{
struct FSourceControlProxyConfig
{
	/** If set, return this value from IsLocal. */
	TOptional<bool> IsLocalOverride;
};
	
/** @return Source control proxy config constructed from the sandbox init args. */
FSourceControlProxyConfig MakeConfigFromInitArgs(const FSandboxInitArgs& InInitArgs);
}

namespace UE::FileSandboxCore
{
inline FSourceControlProxyConfig MakeConfigFromInitArgs(const FSandboxInitArgs& InInitArgs)
{
	const bool bForceNonLocal = EnumHasAnyFlags(InInitArgs.Flags, ESandboxInitFlags::ForceRedirectorsOnRenameInSourceControl);
	return FSourceControlProxyConfig
	{ 
		.IsLocalOverride = bForceNonLocal ? false : TOptional<bool>{}
	};
}
}
