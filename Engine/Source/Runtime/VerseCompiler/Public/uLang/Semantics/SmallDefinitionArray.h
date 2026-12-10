// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#pragma once

#include "uLang/Common/Containers/Array.h"
#include "uLang/Common/Memory/Allocator.h"

namespace uLang
{
class CDefinition;
using SmallDefinitionArray = TArrayG<CDefinition*, TInlineElementAllocator<1>>;
}