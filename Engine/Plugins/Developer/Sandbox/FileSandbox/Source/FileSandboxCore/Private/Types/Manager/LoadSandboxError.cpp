// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/Manager/LoadSandboxError.h"

#include "Containers/UnrealString.h"

namespace UE::FileSandboxCore
{
FString LexToString(ELoadSandboxLoadErrorReason InReason)
{
	static_assert(static_cast<int32>(ELoadSandboxLoadErrorReason::Count) == 6, "Update this switch");
	switch (InReason)
	{
	case ELoadSandboxLoadErrorReason::InvalidDirectory: return TEXT("InvalidDirectory");
	case ELoadSandboxLoadErrorReason::InvalidName: return TEXT("InvalidName");
	case ELoadSandboxLoadErrorReason::IOError: return TEXT("IOError");
	case ELoadSandboxLoadErrorReason::CannotLeaveSandbox: return TEXT("CannotLeaveSandbox");
	case ELoadSandboxLoadErrorReason::IncompatibleVersion: return TEXT("IncompatibleVersion");
	case ELoadSandboxLoadErrorReason::Unspecified: return TEXT("Unspecified");
	default: checkNoEntry(); return TEXT("Unknown");
	}
}
}
