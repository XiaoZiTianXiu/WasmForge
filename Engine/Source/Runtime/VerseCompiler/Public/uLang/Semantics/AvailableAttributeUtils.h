// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Common.h"
#include "uLang/Common/Misc/MathUtils.h"
#include "uLang/Common/Misc/Optional.h"
#include "uLang/SourceProject/UploadedAtFNVersion.h"
#include <cstdint>

namespace uLang
{
    class CDefinition;
    class CSemanticProgram;
    struct SAttribute;

    TOptional<uint64_t> GetAvailableAttributeVersion(const SAttribute& AvailableAttribute, const CSemanticProgram& SemanticProgram);
    TOptional<uint64_t> GetAvailableAttributeVersion(const CDefinition& Definition, const CSemanticProgram& SemanticProgram);
    TOptional<uint64_t> CalculateCombinedAvailableAttributeVersion(const CDefinition& Definition, const CSemanticProgram& SemanticProgram);
    bool IsDefinitionAvailableAtVersion(const CDefinition& Definition, uint64_t Version, const CSemanticProgram& SemanticProgram);
}