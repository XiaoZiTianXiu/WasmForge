// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/Semantics/DeprecatedAttributeUtils.h"

#include "uLang/Common/Text/UTF8String.h"
#include "uLang/Semantics/Attributable.h"
#include "uLang/Semantics/Expression.h"
#include "uLang/Semantics/IntegerLiteralParser.h"
#include "uLang/Semantics/SemanticProgram.h"
#include "uLang/Syntax/VstNode.h"

namespace uLang
{

TOptional<uint64_t> GetDeprecatedAttributeDiscontinuedAtFNVersion(
	const CAttributable& Attributable,
	const CSemanticProgram& Program)
{
	const CClass* DeprecatedClass = Program._deprecatedClass;
	if (!DeprecatedClass)
	{
		return {};
	}

	TOptional<SAttribute> DeprecatedAttr = Attributable.FindAttribute(DeprecatedClass, Program);
	if (!DeprecatedAttr.IsSet())
	{
		return {};
	}

	const CExprArchetypeInstantiation* ArchInst = AsNullable<CExprArchetypeInstantiation>(DeprecatedAttr->_Expression);
	if (!ArchInst)
	{
		return {};
	}

	auto ExtractVersion = [&Program](const CExpressionBase& Expr) -> TOptional<uint64_t>
	{
		const CExprDefinition* Def = AsNullable<CExprDefinition>(&Expr);
		if (!Def)
		{
			return {};
		}

		CSymbol ArgName;
		if (TSPtr<CExprIdentifierData> IdData = AsNullable<CExprIdentifierData>(Def->Element()))
		{
			ArgName = IdData->GetName();
		}
		else if (TSPtr<CExprIdentifierUnresolved> IdUnresolved = AsNullable<CExprIdentifierUnresolved>(Def->Element()))
		{
			ArgName = IdUnresolved->_Symbol;
		}
		if (ArgName != Program._IntrinsicSymbols._DiscontinuedAtFNVersion)
		{
			return {};
		}

		const CExpressionBase* Value = Def->Value().Get();
		if (!Value)
		{
			return {};
		}
		if (const CExprInvokeType* InvokeType = AsNullable<CExprInvokeType>(Value))
		{
			Value = InvokeType->_Argument.Get();
		}
		if (const CExprNumber* NumberExpr = AsNullable<CExprNumber>(Value))
		{
			if (NumberExpr->IsFloat())
			{
				return {};
			}
			// AnalyzeNumberLiteral runs during Deferred_Attributes (via AnalyzeExpressionAst on
			// the archetype instantiation), so the literal is always resolved by the time any
			// of our callers run (validation phases at or after Deferred_Attributes; the
			// telemetry injection at end of SemanticPass_Code). GetIntValue()==0 here means
			// the literal was genuinely DiscontinuedAtFNVersion:=0 or analysis failed (in which
			// case the AST node has been replaced with CExprError and we'd have early-exited).
			// Re-parse the source text only to disambiguate genuine-0 from never-analyzed -
			// even if a future caller fires earlier than analysis, parsing handles it.
			Integer IntValue = NumberExpr->GetIntValue();
			if (IntValue != 0)
			{
				return static_cast<uint64_t>(IntValue);
			}
			const Verse::Vst::Node* ValueVstNode = NumberExpr->GetMappedVstNode();
			if (!ValueVstNode || !ValueVstNode->IsA<Verse::Vst::IntLiteral>())
			{
				return {};
			}
			const CUTF8String& SourceText = ValueVstNode->As<Verse::Vst::IntLiteral>().GetSourceText();
			// Modern (no-octal) parsing: for any non-zero literal the analyzer's SetIntValue
			// has already run and we returned above; this fallback only sees "0" (or, if a
			// future caller does pre-empt analysis, leading-zero numbers will not match the
			// analyzer's choice for legacy packages - so don't rely on the fallback for that).
			const SParsedIntegerLiteral Parsed = ParseIntegerLiteralSourceText(SourceText.AsCString(), /*bUseLegacyOctal=*/false);
			if (Parsed.bOverflowed)
			{
				return {};
			}
			return Parsed.Magnitude;
		}
		return {};
	};

	for (const TSRef<CExpressionBase>& Argument : ArchInst->Arguments())
	{
		if (TOptional<uint64_t> Result = ExtractVersion(*Argument))
		{
			return Result;
		}
	}
	for (const TSRef<CExpressionBase>& Expr : ArchInst->_BodyAst.Exprs())
	{
		if (TOptional<uint64_t> Result = ExtractVersion(*Expr))
		{
			return Result;
		}
	}
	return {};
}

} // namespace uLang
