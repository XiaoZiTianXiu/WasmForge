// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsSchemaTypes.h"
#include "Logging/LogMacros.h"
#include "UObject/ObjectMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogPlainPropsUObject, Log, All);

class FField;
class FProperty;
class UStruct;
namespace PlainProps { struct FSaveContext; };

namespace PlainProps::UE
{

template<uint64 Mask>
static bool HasAny(uint64 Flags)
{
	return (Mask & Flags) != 0;
}

FType			IndexStruct(const UStruct* Struct);
bool			ShouldBind(const UStruct* Struct);
const UStruct*	SkipEmptyBases(const UStruct* Struct);

// Helpers for native UField and FProperty meta bindings
FType			IndexStructMeta(const UStruct* Struct);
FType			IndexStructDefaultInstance(const UStruct* Struct);
bool			HasStructDefaultInstance(const UStruct* Struct);
void 			BindStructMeta(FBindId Id, const UStruct* Struct);
void			BindStructMeta(FBindId Id, FStructSchemaHandle Struct, TConstArrayView<FStructId> RuntimeIds);
void			BindStructDefaultInstance(const UStruct* Struct);

} // namespace PlainProps::UE

