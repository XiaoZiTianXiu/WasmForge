// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Containers/StringConv.h"
#include "UbaHost.h"

using FStringToUbaStringConversion = TStringConversion<TStringConvert<TCHAR, uba::tchar>>;
using FUbaStringToStringConversion = TStringConversion<TStringConvert<uba::tchar, TCHAR>>;

#define TCHAR_TO_UBASTRING(STR) FStringToUbaStringConversion(STR).Get()
#define UBASTRING_TO_TCHAR(STR) FUbaStringToStringConversion(STR).Get()

