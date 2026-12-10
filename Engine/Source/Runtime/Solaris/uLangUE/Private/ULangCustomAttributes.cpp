// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ULangCustomAttributes.h"

#include "AutoRTFM/Defines.h"
#include "ULangUEUtils.h" // for FULangConversionUtils::FStringToULangStr()
#include "VerseVM/VVMCustomAttributeHandler.h"
#include "uLang/Semantics/Expression.h"
#include "uLang/Semantics/SemanticClass.h"
#include "uLang/Semantics/SemanticProgram.h"
#include "uLang/Semantics/TypeVariable.h"

namespace Verse
{

namespace
{
AUTORTFM_DISABLE TSharedPtr<CAttributeValue> CreateProperty(const uLang::CSemanticProgram* SemanticProgram, const uLang::CExpressionBase& ArgValueExpr)
{
	uLang::EAstNodeType ValueNodeType = ArgValueExpr.GetNodeType();

	PRAGMA_DISABLE_SWITCH_UNHANDLED_ENUM_CASE_WARNINGS;
	switch (ValueNodeType)
	{
		case uLang::EAstNodeType::Literal_Logic:
		{
			const uLang::CExprLogic& LogicValue = static_cast<const uLang::CExprLogic&>(ArgValueExpr);
			return MakeShared<CAttributeLogicValue>(LogicValue._Value);
		}

		case uLang::EAstNodeType::Literal_Number:
		{
			const uLang::CExprNumber& NumberValue = static_cast<const uLang::CExprNumber&>(ArgValueExpr);
			if (NumberValue.IsFloat())
			{
				return MakeShared<CAttributeFloatValue>(NumberValue.GetFloatValue());
			}
			else
			{
				return MakeShared<CAttributeIntValue>(NumberValue.GetIntValue());
			}
		}

		case uLang::EAstNodeType::Invoke_MakeArray:
		{
			const uLang::CExprMakeArray& MakeArrayExpr = static_cast<const uLang::CExprMakeArray&>(ArgValueExpr);
			TSharedPtr<CAttributeArrayValue> ArrayProp = MakeShared<CAttributeArrayValue>();

			const uLang::TArray<uLang::TSRef<uLang::CExpressionBase>>& ArrayExprs = MakeArrayExpr.GetSubExprs();
			for (const uLang::TSRef<uLang::CExpressionBase>& Expr : ArrayExprs)
			{
				ArrayProp->Value.Emplace(CreateProperty(SemanticProgram, *Expr));
			}

			return ArrayProp;
		}

		case uLang::EAstNodeType::Literal_String:
		{
			const uLang::CExprString& StringValue = static_cast<const uLang::CExprString&>(ArgValueExpr);
			return MakeShared<CAttributeStringValue>(FULangConversionUtils::ULangStrToFString(StringValue._String));
		}

		case uLang::EAstNodeType::Invoke_ArchetypeInstantiation:
		{
			const uLang::CExprArchetypeInstantiation& ArchetypeInstantiationExpr = static_cast<const uLang::CExprArchetypeInstantiation&>(ArgValueExpr);
			const uLang::CClass* AttributeClass = ArchetypeInstantiationExpr.GetClassOrInterface(*SemanticProgram);
			ULANG_ASSERT(AttributeClass);

			TSharedPtr<CAttributeClassValue> ChildObjectProp = MakeShared<CAttributeClassValue>();
			const uLang::CNominalType* AttrNominalType = AttributeClass->GetNormalType().AsNominalType();
			ULANG_ASSERT(AttrNominalType != nullptr);

			ChildObjectProp->ClassType = MakeShared<CAttributeTypeValue>();
			ChildObjectProp->ClassType->TypeName = FULangConversionUtils::ULangStrToFString(AttributeClass->GetParametricTypeScope().GetScopeName().AsStringView());
			ChildObjectProp->ClassType->FullTypeName = FULangConversionUtils::ULangStrToFString(AttrNominalType->AsCode());

			for (const uLang::STypeVariableSubstitution& InstanceArg : AttributeClass->_TypeVariableSubstitutions)
			{
				if (InstanceArg._TypeVariable->_ExplicitParam && InstanceArg._TypeVariable->_NegativeTypeVariable)
				{
					ChildObjectProp->ClassType->TypeArgs.Add(FULangConversionUtils::ULangStrToFString(InstanceArg._PositiveType->GetNormalType().AsCode()));
				}
			}

			for (const uLang::TSRef<uLang::CExpressionBase>& ArgExpr : ArchetypeInstantiationExpr.Arguments())
			{
				uLang::CExprDefinition* ArgExprDef = ArgExpr.As<uLang::CExprDefinition>();
				ULANG_ASSERTF(ArgExprDef != nullptr, "Invalid attribute value");

				const uLang::TSPtr<uLang::CExprIdentifierData> identData = ArgExprDef->Element().As<uLang::CExprIdentifierData>();
				FName DefName = FULangConversionUtils::ULangStrToFName(identData->GetName().AsStringView());

				const uLang::TSPtr<uLang::CExprInvokeType>& InvokeValueExpr = ArgExprDef->Value().As<uLang::CExprInvokeType>();
				uLang::CExpressionBase& ValueExpr = *InvokeValueExpr->_Argument;

				ChildObjectProp->Value.Emplace(DefName, CreateProperty(SemanticProgram, ValueExpr));
			}
			return ChildObjectProp;
		}

		case uLang::EAstNodeType::Invoke_MakeOption:
		{
			const uLang::CExprMakeOption& MakeOptionExpr = static_cast<const uLang::CExprMakeOption&>(ArgValueExpr);

			// Get the optional-inner expression. We're just going to drop the optional part on the floor
			uLang::TSPtr<uLang::CExpressionBase> OptionalInner = MakeOptionExpr.Operand();
			if (OptionalInner.IsValid())
			{
				return CreateProperty(SemanticProgram, *OptionalInner);
			}
		}
		break;

		case uLang::EAstNodeType::Identifier_Data:
		{
			const uLang::CExprIdentifierData& IdentData = static_cast<const uLang::CExprIdentifierData&>(ArgValueExpr);

			uLang::CExpressionBase* AstNode = IdentData._DataDefinition.GetAstNode();
			ULANG_ASSERT(AstNode->GetNodeType() == uLang::EAstNodeType::Definition_Data);

			const uLang::CExprDataDefinition& DataDef = static_cast<const uLang::CExprDataDefinition&>(*AstNode);
			return CreateProperty(SemanticProgram, *DataDef.Value());
		}

		case uLang::EAstNodeType::Invoke_Type:
		{
			const uLang::CExprInvokeType& InvokeType = static_cast<const uLang::CExprInvokeType&>(ArgValueExpr);
			return CreateProperty(SemanticProgram, *InvokeType._Argument.As<uLang::CExprInvocation>());
		}

		case uLang::EAstNodeType::Invoke_Invocation:
		{
			const uLang::CExprInvocation& InvocationExpr = static_cast<const uLang::CExprInvocation&>(ArgValueExpr);
			const uLang::TSPtr<uLang::CExprIdentifierFunction>& InvocationFuncExpr = InvocationExpr.GetCallee().As<uLang::CExprIdentifierFunction>();
			ULANG_ASSERT(InvocationFuncExpr->_Function.AsNameStringView() == "MakeMessageInternal");
			
			const uLang::TSPtr<uLang::CExprMakeTuple>& MakeTupleExpr = InvocationExpr.GetArgument().As<uLang::CExprMakeTuple>();
			const uLang::TArray<uLang::TSRef<uLang::CExpressionBase>>& TupleArgs = MakeTupleExpr->GetSubExprs();
			ULANG_ASSERT(TupleArgs.Num() >= 2 && TupleArgs[1].As<uLang::CExprString>())
			
			// Arg[0] -> localization identifier
			// Arg[1] -> default localization string
			return CreateProperty(SemanticProgram, *TupleArgs[1]);
		}

		default:
			ULANG_ERRORF("Unsupported attribute value expression");
			break;
	}
	PRAGMA_RESTORE_SWITCH_UNHANDLED_ENUM_CASE_WARNINGS;

	return nullptr;
}

} // namespace

TSharedPtr<CAttributeValue> ExtractCustomAttributeInfo(const uLang::CSemanticProgram* SemanticProgram, const uLang::CExpressionBase* Attribute)
{
	PRAGMA_DISABLE_SWITCH_UNHANDLED_ENUM_CASE_WARNINGS;
	AutoRTFM::UnreachableIfClosed();

	switch (Attribute->GetNodeType())
	{
		case uLang::EAstNodeType::Identifier_Class:
		{
			// Simple no-arguments attribute class type
			const uLang::CExprIdentifierClass& AttrIdentifier = *static_cast<const uLang::CExprIdentifierClass*>(Attribute);
			const uLang::CClass* AttrClass = AttrIdentifier.GetClass(*SemanticProgram);

			TSharedPtr<CAttributeTypeValue> Payload = MakeShared<CAttributeTypeValue>();
			Payload->TypeName = FULangConversionUtils::ULangStrToFString(AttrClass->AsNameStringView());
			Payload->FullTypeName = Payload->TypeName;
			return Payload;
		}

		case uLang::EAstNodeType::Invoke_Invocation:
		{
			// Constructor invocation - assumes a single arg forwarded to a single data member
			const uLang::CExprInvocation& AttrInvocation = *static_cast<const uLang::CExprInvocation*>(Attribute);

			const uLang::CNormalType& AttrType = AttrInvocation.GetResultType(*SemanticProgram)->GetNormalType();
			ULANG_ASSERT(AttrType.GetKind() == uLang::ETypeKind::Class);
			const uLang::CClass& AttrClass = static_cast<const uLang::CClass&>(AttrType);

			TSharedPtr<CAttributeClassValue> Payload = MakeShared<CAttributeClassValue>();

			Payload->ClassType = MakeShared<CAttributeTypeValue>();
			Payload->ClassType->TypeName = FULangConversionUtils::ULangStrToFString(AttrClass.AsCode());
			Payload->ClassType->FullTypeName = Payload->ClassType->TypeName;

			// Note: this uses the parameter name rather than the data member name,
			// because the data member may not be visible in the digest.
			const uLang::CExpressionBase& AttrCallee = *AttrInvocation.GetCallee();
			ULANG_ASSERTF(AttrCallee.GetNodeType() == uLang::EAstNodeType::Identifier_Function, "Unimplemented attribute type");
			const uLang::CFunction& AttrFunction = static_cast<const uLang::CExprIdentifierFunction&>(AttrCallee)._Function;
			ULANG_ASSERT(AttrFunction._Signature.NumParams() == 1);
			const uLang::CDataDefinition* DataDef = AttrFunction._Signature.GetParams()[0];
			FName DefName = FULangConversionUtils::ULangStrToFName(DataDef->GetName().AsStringView());
			const uLang::CExpressionBase& ArgValueExpr = *AttrInvocation.GetArgument();

			Payload->Value.Emplace(DefName, CreateProperty(SemanticProgram, ArgValueExpr));
			return Payload;
		}

		case uLang::EAstNodeType::Invoke_ArchetypeInstantiation:
		{
			const uLang::CExprArchetypeInstantiation& AttrArchetype = *static_cast<const uLang::CExprArchetypeInstantiation*>(Attribute);
			return CreateProperty(SemanticProgram, *Attribute);
		}

		default:
		{
			ULANG_ERRORF("Unsupported attribute type");
			return nullptr;
		}
	}
	PRAGMA_RESTORE_SWITCH_UNHANDLED_ENUM_CASE_WARNINGS;
}

} // namespace Verse
