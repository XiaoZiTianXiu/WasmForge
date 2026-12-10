// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Common.h"

namespace uLang
{
/**
 * Implementation of uLangCore assert hook
 */
VERSEPROGRAMHOSTSERVICES_API EErrorAction DefaultAssertHandler(EAssertSeverity Severity, const char* ExprText, const char* FileText, int32_t Line, const char* Format, ...);

/**
 * Implementation of uLangCore message logging hook
 */
VERSEPROGRAMHOSTSERVICES_API void DefaultLogMessage(ELogVerbosity Verbosity, const char* Format, ...);
}
