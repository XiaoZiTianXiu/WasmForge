// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "uLang/Common/Text/UTF8String.h"

namespace uLang
{
// Returns true if OutFilename was set to the correct path.
bool GetCurrentExecutablePath(CUTF8String& OutFilename);
}    // namespace uLang
