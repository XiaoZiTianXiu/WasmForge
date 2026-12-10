// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/Semantics/DeprecatedUsageTelemetryInjection.h"

#include "uLang/Common/Text/UTF8String.h"
#include "uLang/Diagnostics/Diagnostics.h"
#include "uLang/Semantics/Definition.h"
#include "uLang/Semantics/DeprecatedAttributeUtils.h"
#include "uLang/Semantics/Expression.h"
#include "uLang/Semantics/SemanticScope.h"

namespace uLang
{

void CDeprecatedUsageTelemetryInjection::RecordIfRelevant(
	const CSemanticProgram& Program,
	const CAstPackage& Package,
	const CDefinition& Definition,
	CDiagnostics& Diagnostics) const
{
	// Attributes live on the prototype, not on instantiated/overriding definitions - mirrors
	// SemanticAnalyzer.cpp's inline check (~11933) which routes IsDeprecated through the
	// accessibility root. Calling IsDeprecated/GetAttributes directly on `Definition` trips
	// the GetAttributes ensure when the visitor surfaces a parametric instantiation.
	const CDefinition& AttrRoot = Definition.GetDefinitionAccessibilityRoot();
	if (!AttrRoot.IsDeprecated())
	{
		return;
	}

	CUTF8String QualifiedName(
		"%s/%s",
		Definition._EnclosingScope.GetScopePath('/', CScope::EPathMode::PrefixSeparator).AsCString(),
		Definition.AsNameCString());

	// Above the cutoff -> tracked as discontinued (matches analyzer's 3695); below or unset
	// -> deprecated.
	const TOptional<uint64_t> CutoffVersion = GetDeprecatedAttributeDiscontinuedAtFNVersion(AttrRoot.GetAttributes(), Program);
	const bool bIsAtOrAboveCutoff = CutoffVersion.IsSet()
		&& static_cast<uint64_t>(Package._UploadedAtFNVersion) >= CutoffVersion.GetValue();
	if (bIsAtOrAboveCutoff)
	{
		Diagnostics.AppendUseOfDiscontinuedDefinition(Move(QualifiedName));
	}
	else
	{
		Diagnostics.AppendUseOfDeprecatedDefinition(Move(QualifiedName));
	}
}

} // namespace uLang
