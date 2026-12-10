// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Common.h"
#include "uLang/Common/Containers/Array.h"
#include "uLang/Common/Text/UTF8StringView.h"
#include "uLang/Common/Text/UTF8String.h"

namespace uLang
{
namespace CmdLineUtils
{

VERSEPROGRAMHOSTSERVICES_API void ParseCommandLine(int ArgC, char* ArgV[], TArray<CUTF8String>& OutTokens, TArray<CUTF8String>& OutSwitches);
VERSEPROGRAMHOSTSERVICES_API bool ParseSwitchValue(const CUTF8StringView& Switch, const CUTF8StringView& Match, CUTF8StringView& OutValue, bool bCaseSensitive = false);
VERSEPROGRAMHOSTSERVICES_API void SplitListValue(const CUTF8StringView& SwitchValue, TArray<CUTF8StringView>& OutList, const bool bTrim = true, const bool bIgnoreEmpty = true, UTF8Char Delim = ';');

}
}
