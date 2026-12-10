// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnsyncCommon.h"

namespace unsync {

struct FCmdVerifyOptions
{
	FPath			   Input;
};

int32 CmdVerify(const FCmdVerifyOptions& Options);

}  // namespace unsync
