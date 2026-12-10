// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Text/UTF8String.h"

namespace uLang
{
    class CUTF8StringView;

    namespace VerseStringEscaping
    {
        ULANGCORE_API CUTF8String EscapeString(const CUTF8StringView& StringView);
    }
}