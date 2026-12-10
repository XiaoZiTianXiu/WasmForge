// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM/Defines.h"
#include "Templates/Function.h"
#include "uLang/Common/Common.h"

namespace uLang
{
	class CAstPackage;
	class CDefinition;
	class CSemanticProgram;

	/// Walks every user-scope (PublicUser/InternalUser) source package in Program after
	/// SemanticPass_Code and invokes OnReference for each identifier that resolves to a
	/// CDefinition (functions, data, classes, interfaces, enums, type aliases, modules,
	/// module aliases, overloaded function candidates). Shared between the marker-attribute
	/// telemetry injections so each injection only owns its filter+append logic, not the walk.
	AUTORTFM_DISABLE VERSECOMPILER_API void ForEachDefinitionReferenceInUserPackages(
		const CSemanticProgram& Program,
		const TFunction<void(const CAstPackage& Package, const CDefinition& Definition)>& OnReference);
}
