// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "VerseVM/VVMCustomAttributeHandler.h"

// Forward declarations
namespace uLang
{
class CExpressionBase;
class CSemanticProgram;
} // namespace uLang

namespace Verse
{
ULANGUE_API TSharedPtr<CAttributeValue> ExtractCustomAttributeInfo(const uLang::CSemanticProgram* SemanticProgram, const uLang::CExpressionBase* Attribute);
} // namespace Verse
