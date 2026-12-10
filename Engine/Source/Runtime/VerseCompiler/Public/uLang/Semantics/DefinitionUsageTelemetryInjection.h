// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM/Defines.h"
#include "uLang/Common/Common.h"
#include "uLang/CompilerPasses/ApiLayerInjections.h"

namespace uLang
{
	class CAstPackage;
	class CDefinition;
	class CDiagnostics;
	class CSemanticProgram;

	/// Abstract base for marker-attribute telemetry injections. Owns the pass gate, the
	/// HasErrors() short-circuit, and the AST walk; concrete subclasses provide the filter
	/// (which attribute they care about) and the Append* call. Knows nothing about
	/// @experimental, @deprecated, or @discontinued - that lives entirely in the subclasses.
	class AUTORTFM_DISABLE CDefinitionUsageTelemetryInjection : public IIntraSemAnalysisInjection
	{
	public:
		VERSECOMPILER_API virtual bool Ingest(
			const SIntraSemInjectArgs& Args,
			const SProgramContext& ProgramContext,
			const SBuildContext& BuildContext) final;

	protected:
		/// Called once per identifier reference to a CDefinition in a user-scope package.
		/// Subclasses check whatever marker attribute they care about and Append on Diagnostics
		/// if relevant. Program is provided for subclasses that need to resolve attribute classes
		/// (e.g. @deprecated{DiscontinuedAtFNVersion := N}).
		virtual void RecordIfRelevant(
			const CSemanticProgram& Program,
			const CAstPackage& Package,
			const CDefinition& Definition,
			CDiagnostics& Diagnostics) const = 0;
	};
}
