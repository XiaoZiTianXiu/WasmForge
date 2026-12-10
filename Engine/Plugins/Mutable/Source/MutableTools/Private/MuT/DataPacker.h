// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Operations.h"
#include "MuT/AST.h"

namespace UE::Mutable::Private { struct FProgram; }

namespace UE::Mutable::Private
{
	class CompilerOptions;

    /** Convert constant data to different formats, based on their usage. */
    extern void DataOptimise( const CompilerOptions*, ASTOpList& roots );

}
