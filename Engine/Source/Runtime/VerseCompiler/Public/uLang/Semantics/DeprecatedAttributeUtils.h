// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Common.h"
#include "uLang/Common/Misc/Optional.h"
#include <cstdint>

namespace uLang
{
	class CAttributable;
	class CSemanticProgram;

	/// Read the cutoff version off an @deprecated{DiscontinuedAtFNVersion := X} attribute.
	/// Returns empty if the attribute is missing the DiscontinuedAtFNVersion field or it isn't
	/// a parseable integer literal.
	VERSECOMPILER_API TOptional<uint64_t> GetDeprecatedAttributeDiscontinuedAtFNVersion(
		const CAttributable& Attributable,
		const CSemanticProgram& Program);
}
