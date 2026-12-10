// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/Semantics/SemanticProgram.h"

#include "uLang/Common/Algo/AllOf.h"
#include "uLang/Common/Text/FilePathUtils.h"
#include "uLang/Semantics/Expression.h"
#include "uLang/Semantics/MemberOrigin.h"
#include "uLang/Semantics/SemanticFunction.h"
#include "uLang/Semantics/SmallDefinitionArray.h"
#include "uLang/Semantics/TypeAlias.h"
#include "uLang/Semantics/TypeVariable.h"
#include "uLang/Semantics/VisitSet.h"
#include "uLang/SourceProject/VerseVersion.h"

#include <initializer_list>
#include <limits>

namespace uLang
{
//=======================================================================================
// CModule
//=======================================================================================

CModule::CModule(const CSymbol& Name, CScope& EnclosingScope)
    : CDefinition(StaticDefinitionKind, EnclosingScope, Name)
    , CNominalType(StaticTypeKind, EnclosingScope.GetProgram())
    , CLogicalScope(CScope::EKind::Module, &EnclosingScope, EnclosingScope.GetProgram())
{
}

CModulePart& CModule::CreatePart(CScope* ParentScope, bool bExplicitDefinition)
{
    return *_Parts[_Parts.AddNew(*this, ParentScope, bExplicitDefinition, CScope::GetProgram())];
}

bool CModule::IsExplicitDefinition() const
{
    // A module definition is explicit if any of its parts was explicitly defined
    for (const CModulePart* Part : _Parts)
    {
        if (Part->IsExplicitDefinition())
        {
            return true;
        }
    }

    return false;
}

SmallDefinitionArray CModule::FindInstanceMember(const CSymbol& Name, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const
{
    if (TryMarkVisited(VisitSet))
    {
        return FindDefinitions(Name, Origin, Qualifier, ContextPackage, VisitSet);
    }
    return SmallDefinitionArray();
}

void CModule::MarkPersistenceCompatConstraint() const
{
    if (IsPersistenceCompatConstraint())
    {
        return;
    }
    _bPersistenceCompatConstraint = true;
    if (_Parent)
    {
        if (const CModule* ParentModule = _Parent->GetModule())
        {
            ParentModule->MarkPersistenceCompatConstraint();
        }
    }
}

void CModule::MarkEntitlementCompatConstraint() const
{
    if (IsEntitlementCompatConstraint())
    {
        return;
    }
    _bEntitlementCompatConstraint = true;
    if (_Parent)
    {
        if (const CModule* ParentModule = _Parent->GetModule())
        {
            ParentModule->MarkEntitlementCompatConstraint();
        }
    }
}

SmallDefinitionArray CModule::FindDefinitions(const CSymbol& Name, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const
{
    SmallDefinitionArray Definitions = CLogicalScope::FindDefinitions(Name, Origin, Qualifier, ContextPackage, VisitSet);
    if (GetConstrainedDefinition() && Origin != EMemberOrigin::Original)
    {
        if (const CModule* ConstrainedModule = GetConstrainedDefinition()->AsNullable<CModule>())
        {
            Definitions.Append(ConstrainedModule->FindDefinitions(Name, Origin, Qualifier, ContextPackage, VisitSet));
        }
    }
    return Definitions;
}

void CModule::ForAllDefinitions(
    EMemberOrigin Origin,
    const TFunction<void(const CDefinition&)>& Functor,
    CVisitSet& VisitSet) const
{
    CLogicalScope::ForAllDefinitions(Origin, Functor, VisitSet);
    if (GetConstrainedDefinition() && Origin != EMemberOrigin::Original)
    {
        if (const CModule* ConstrainedModule = GetConstrainedDefinition()->AsNullable<CModule>())
        {
            ConstrainedModule->ForAllDefinitions(EMemberOrigin::InheritedOrOriginal, Functor, VisitSet);
        }
    }
}

//=======================================================================================
// CIntrinsicSymbols
//=======================================================================================

void CIntrinsicSymbols::Initialize(CSymbolTable& Symbols)
{
#define OPERATOR_OP_NAME_PREFIX "operator'"
#define PREFIX_OP_NAME_PREFIX "prefix'"
#define POSTFIX_OP_NAME_PREFIX "postfix'"
#define OP_NAME_SUFFIX "'"
#define OPERATOR_OP_NAME(NAME) OPERATOR_OP_NAME_PREFIX #NAME OP_NAME_SUFFIX
#define PREFIX_OP_NAME(NAME) PREFIX_OP_NAME_PREFIX #NAME OP_NAME_SUFFIX
    _OperatorOpNamePrefix = OPERATOR_OP_NAME_PREFIX;
    _PrefixOpNamePrefix = PREFIX_OP_NAME_PREFIX;
    _PostfixOpNamePrefix = POSTFIX_OP_NAME_PREFIX;
    _OpNameSuffix = OP_NAME_SUFFIX;
    _OpNameNegate = Symbols.AddChecked(PREFIX_OP_NAME(-));
    _OpNameAdd = Symbols.AddChecked(OPERATOR_OP_NAME(+));
    _OpNameSub = Symbols.AddChecked(OPERATOR_OP_NAME(-));
    _OpNameMul = Symbols.AddChecked(OPERATOR_OP_NAME(*));
    _OpNameDiv = Symbols.AddChecked(OPERATOR_OP_NAME(/));
    _OpNameLess = Symbols.AddChecked(OPERATOR_OP_NAME(<));
    _OpNameLessEqual = Symbols.AddChecked(OPERATOR_OP_NAME(<=));
    _OpNameGreater = Symbols.AddChecked(OPERATOR_OP_NAME(>));
    _OpNameGreaterEqual = Symbols.AddChecked(OPERATOR_OP_NAME(>=));
    _OpNameEqual = Symbols.AddChecked(OPERATOR_OP_NAME(=));
    _OpNameNotEqual = Symbols.AddChecked(OPERATOR_OP_NAME(<>));
    _OpNameAddRMW = Symbols.AddChecked(OPERATOR_OP_NAME(+=));
    _OpNameSubRMW = Symbols.AddChecked(OPERATOR_OP_NAME(-=));
    _OpNameMulRMW = Symbols.AddChecked(OPERATOR_OP_NAME(*=));
    _OpNameDivRMW = Symbols.AddChecked(OPERATOR_OP_NAME(/=));
    _OpNameCall = Symbols.AddChecked(OPERATOR_OP_NAME(()));
    _OpNameQuery = Symbols.AddChecked(OPERATOR_OP_NAME(?));
#undef OPERATOR_OP_NAME
#undef PREFIX_OP_NAME
#undef OPERATOR_OP_NAME_PREFIX
#undef PREFIX_OP_NAME_PREFIX
#undef POSTFIX_OP_NAME_PREFIX
#undef OP_NAME_SUFFIX
    _FuncNameAbs = Symbols.AddChecked("Abs");
    _FuncNameCeil = Symbols.AddChecked("Ceil");
    _FuncNameFloor = Symbols.AddChecked("Floor");
    _FuncNameWeakMap = Symbols.AddChecked("weak_map");
    _FuncNameFitsInPlayerMap = Symbols.AddChecked("FitsInPlayerMap");
    _FieldNameLength = Symbols.AddChecked("Length");
    _Wildcard = Symbols.AddChecked("_");
    _Inf = Symbols.AddChecked("Inf");
    _NaN = Symbols.AddChecked("NaN");
    _ExtensionFieldPrefix = "operator'.";
    _ExtensionFieldSuffix = "'";

    // @available
    _MinUploadedAtFNVersion = Symbols.AddChecked("MinUploadedAtFNVersion");

    // @deprecated
    _Message = Symbols.AddChecked("Message");
    _DiscontinuedAtFNVersion = Symbols.AddChecked("DiscontinuedAtFNVersion");

    _VersePath = Symbols.AddChecked("VersePath");
}

CSymbol CIntrinsicSymbols::GetArithmeticOpName(CExprBinaryArithmetic::EOp Op) const
{
    switch (Op)
    {
    case CExprBinaryArithmetic::EOp::Add: return _OpNameAdd;
    case CExprBinaryArithmetic::EOp::Sub: return _OpNameSub;
    case CExprBinaryArithmetic::EOp::Mul: return _OpNameMul;
    case CExprBinaryArithmetic::EOp::Div: return _OpNameDiv;
    default: ULANG_UNREACHABLE();
    }
}

CSymbol CIntrinsicSymbols::GetComparisonOpName(CExprComparison::EOp Op) const
{
    switch (Op)
    {
    case CExprComparison::EOp::gt:    return _OpNameGreater;
    case CExprComparison::EOp::gteq:  return _OpNameGreaterEqual;
    case CExprComparison::EOp::lt:    return _OpNameLess;
    case CExprComparison::EOp::lteq:  return _OpNameLessEqual;
    case CExprComparison::EOp::eq:    return _OpNameEqual;
    case CExprComparison::EOp::noteq: return _OpNameNotEqual;
    default: ULANG_UNREACHABLE();
    }
}

CSymbol CIntrinsicSymbols::GetAssignmentOpName(CExprAssignment::EOp Op) const
{
    switch (Op)
    {
    case CExprAssignment::EOp::addAssign: return _OpNameAddRMW;
    case CExprAssignment::EOp::subAssign: return _OpNameSubRMW;
    case CExprAssignment::EOp::mulAssign: return _OpNameMulRMW;
    case CExprAssignment::EOp::divAssign: return _OpNameDivRMW;
    case CExprAssignment::EOp::assign: default: ULANG_UNREACHABLE();
    }
}

CUTF8String CIntrinsicSymbols::MakeExtensionFieldOpName(CSymbol Symbol) const
{
    CUTF8StringBuilder Builder;
    Builder.Append(_ExtensionFieldPrefix);
    Builder.Append(Symbol.AsStringView());
    Builder.Append(_ExtensionFieldSuffix);
    return Builder.MoveToString();
}

CUTF8StringView CIntrinsicSymbols::StripExtensionFieldOpName(CSymbol Symbol) const
{
    return Symbol.AsStringView()
        .SubViewTrimBegin(_ExtensionFieldPrefix.ByteLen())
        .SubViewTrimEnd(_ExtensionFieldSuffix.ByteLen());
}

bool CIntrinsicSymbols::IsOperatorOpName(CSymbol Name) const
{
    CUTF8StringView View = Name.AsStringView();
    return View.StartsWith(_OperatorOpNamePrefix) && View.EndsWith(_OpNameSuffix);
}

bool CIntrinsicSymbols::IsPrefixOpName(CSymbol Name) const
{
    CUTF8StringView View = Name.AsStringView();
    return View.StartsWith(_PrefixOpNamePrefix) && View.EndsWith(_OpNameSuffix);
}

bool CIntrinsicSymbols::IsPostfixOpName(CSymbol Name) const
{
    CUTF8StringView View = Name.AsStringView();
    return View.StartsWith(_PostfixOpNamePrefix) && View.EndsWith(_OpNameSuffix);
}

SmallDefinitionArray CCompatConstraintRoot::FindDefinitions(const CSymbol& Name, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const
{
    SmallDefinitionArray Definitions = CLogicalScope::FindDefinitions(Name, Origin, Qualifier, ContextPackage, VisitSet);
    if (Origin != EMemberOrigin::Original)
    {
        Definitions.Append(GetProgram().FindDefinitions(Name, EMemberOrigin::InheritedOrOriginal, Qualifier, ContextPackage, VisitSet));
    }
    return Definitions;
}

void CCompatConstraintRoot::ForAllDefinitions(
    EMemberOrigin Origin,
    const TFunction<void(const CDefinition&)>& Functor,
    CVisitSet& VisitSet) const
{
    CLogicalScope::ForAllDefinitions(Origin, Functor, VisitSet);
    if (Origin != EMemberOrigin::Original)
    {
        GetProgram().ForAllDefinitions(EMemberOrigin::InheritedOrOriginal, Functor, VisitSet);
    }
}

//=======================================================================================
// CSemanticProgram
//=======================================================================================

void CSemanticProgram::Initialize(TSPtr<CSymbolTable> Symbols)
{
    if (!Symbols)
    {
        // Create default symbol table since a shared one was not provided
        _Symbols.SetNew();
    }
    else
    {
        _Symbols = Symbols;
    }

    _IntrinsicSymbols.Initialize(*_Symbols);

    ULANG_ASSERTF(_EpicInternalModulePrefixes.IsEmpty(), "`CSemanticProgram` should not be initialized multiple times");
    _EpicInternalModulePrefixes.Add("/Verse.org/");
    _EpicInternalModulePrefixes.Add("/UnrealEngine.com/");
    _EpicInternalModulePrefixes.Add("/Fortnite.com/");
}

const CFunction* CSemanticProgram::GetTaskFunction() const
{
    return _taskFunction.Get();
}

const CClass* CSemanticProgram::GetTaskClass() const
{
    const CFunction* TaskFunction = GetTaskFunction();
    if (!TaskFunction)
    {
        return nullptr;
    }
    const CTypeBase& ReturnType = TaskFunction->_Signature.GetFunctionType()->GetReturnType();
    const CTypeType& ReturnTypeType = ReturnType.GetNormalType().AsChecked<CTypeType>();
    return &ReturnTypeType.PositiveType()->GetNormalType().AsChecked<CClass>();
}

const CTypeBase* CSemanticProgram::InstantiateTaskType(const CTypeBase* TypeArgument)
{
    const CFunction* TaskFunction = GetTaskFunction();
    if (!TaskFunction)
    {
        return nullptr;
    }
    const CFunctionType* InstTaskType = SemanticTypeUtils::Instantiate(TaskFunction->_Signature.GetFunctionType(), TaskFunction->GetPackage()->_UploadedAtFNVersion);
    // `task` does not make use of the negative part of the type argument.  Any
    // type at or above `TypeArgument` will do.
    bool bConstrained = SemanticTypeUtils::Constrain(&GetOrCreateTypeType(&_anyType, TypeArgument), &InstTaskType->GetParamsType(), TaskFunction->GetPackage()->_UploadedAtFNVersion);
    ULANG_ASSERTF(bConstrained, "Expected %s <= t for task(t)", TypeArgument->AsCode(ETypeSyntaxPrecedence::Comparison).AsCString());
    const CTypeType& ParamTypeType = InstTaskType->GetParamsType().GetNormalType().AsChecked<CTypeType>();
    const CFlowType* ParamNegativeFlowType = ParamTypeType.NegativeType()->AsFlowType();
    ULANG_ASSERTF(ParamNegativeFlowType, "Failed to cast Type.");
    // The negative part of the parameter type is now dead.  Prune flow edges
    // to improve instantiation cache.
    ParamNegativeFlowType->EmptyFlowEdges();
    const CTypeType& ReturnTypeType = InstTaskType->GetReturnType().GetNormalType().AsChecked<CTypeType>();
    return ReturnTypeType.PositiveType();
}

const CFunction* CSemanticProgram::GetAwaitableFunction() const
{
    return _awaitableFunction.Get();
}

const CClass* CSemanticProgram::GetAwaitableInterface() const
{
    const CFunction* AwaitableFunction = GetAwaitableFunction();
    if (!AwaitableFunction)
    {
        return nullptr;
    }
    const CTypeBase& ReturnType = AwaitableFunction->_Signature.GetFunctionType()->GetReturnType();
    const CTypeType& ReturnTypeType = ReturnType.GetNormalType().AsChecked<CTypeType>();
    return &ReturnTypeType.PositiveType()->GetNormalType().AsChecked<CClass>();
}

const CClass* CSemanticProgram::GetLeaderboardClassDefinition() const
{
    return _leaderboardClassDefinition.Get();
}

const CClass* CSemanticProgram::GetEntitlementClassDefinition() const
{
    return _entitlementClassDefinition.Get();
}

CSnippet& CSemanticProgram::GetOrCreateSnippet(const CSymbol& Path, CScope* ParentScope)
{
    // First, try to find the snippet
    CSnippet* Snippet = _Snippets.Find(Path);
    if (Snippet)
    {
        return *Snippet;
    }

    // Create it if not found
    TURef<CSnippet> NewSnippet = TURef<CSnippet>::New(Path, ParentScope, *this);
    Snippet = NewSnippet.Get();
    _Snippets.Add(Move(NewSnippet));
    return *Snippet;
}

CSnippet* CSemanticProgram::FindSnippet(const CUTF8StringView& NameStr) const
{
    CSnippet* FoundSnippet = nullptr;

    TOptional<CSymbol> MaybeSymbol = _Symbols->Find(NameStr);
    if (MaybeSymbol)
    {
        FoundSnippet = _Snippets.Find(*MaybeSymbol);
    }

    return FoundSnippet;
}

CArrayType& CSemanticProgram::GetOrCreateArrayType(const CTypeBase* ElementType)
{
    ULANG_ASSERTF(ElementType, "Unexpected null element type for array type");
    CArrayType* ArrayType = _ArrayTypes.Find(ElementType);
    if (!ArrayType)
    {
        TURef<CArrayType> NewArrayType = TURef<CArrayType>::New(*this, ElementType);
        ArrayType = NewArrayType;
        _ArrayTypes.Add(Move(NewArrayType));
    }
    return *ArrayType;
}

CGeneratorType& CSemanticProgram::GetOrCreateGeneratorType(const CTypeBase* ElementType)
{
    ULANG_ASSERTF(ElementType, "Unexpected null element type for generator type");
    CGeneratorType* GeneratorType = _GeneratorTypes.Find(ElementType);
    if (!GeneratorType)
    {
        TURef<CGeneratorType> NewGeneratorType = TURef<CGeneratorType>::New(*this, ElementType);
        GeneratorType = NewGeneratorType;
        _GeneratorTypes.Add(Move(NewGeneratorType));
    }
    return *GeneratorType;
}

CMapType& CSemanticProgram::GetOrCreateMapType(const CTypeBase* KeyType, const CTypeBase* ValueType)
{
    ULANG_ASSERTF(KeyType, "Unexpected null element type for map key type");
    ULANG_ASSERTF(ValueType, "Unexpected null element type for map value type");
    return GetOrCreateMapType(*KeyType, *ValueType, false);
}

CMapType& CSemanticProgram::GetOrCreateWeakMapType(const CTypeBase& KeyType, const CTypeBase& ValueType)
{
    return GetOrCreateMapType(KeyType, ValueType, true);
}

CMapType& CSemanticProgram::GetOrCreateMapType(const CTypeBase& KeyType, const CTypeBase& ValueType, bool bWeak)
{
    CMapType* MapType = _MapTypes.Find(CMapType::SKey{&KeyType, &ValueType, bWeak});
    if (!MapType)
    {
        TURef<CMapType> NewMapType = TURef<CMapType>::New(*this, KeyType, ValueType, bWeak);
        MapType = NewMapType;
        _MapTypes.Add(Move(NewMapType));
    }
    return *MapType;
}

CPointerType& CSemanticProgram::GetOrCreatePointerType(const CTypeBase* NegativeValueType, const CTypeBase* PositiveValueType)
{
    ULANG_ASSERTF(NegativeValueType, "Unexpected null value type for variable type");
    ULANG_ASSERTF(PositiveValueType, "Unexpected null value type for variable type");
    CPointerType* PointerType = _PointerTypes.Find({NegativeValueType, PositiveValueType});
    if (!PointerType)
    {
        TURef<CPointerType> NewPointerType = TURef<CPointerType>::New(*this, NegativeValueType, PositiveValueType);
        PointerType = NewPointerType;
        _PointerTypes.Add(Move(NewPointerType));
    }
    return *PointerType;
}

CReferenceType& CSemanticProgram::GetOrCreateReferenceType(const CTypeBase* NegativeValueType, const CTypeBase* PositiveValueType)
{
    ULANG_ASSERTF(NegativeValueType, "Unexpected null value type for variable type");
    ULANG_ASSERTF(PositiveValueType, "Unexpected null value type for variable type");
    CReferenceType* ReferenceType = _ReferenceTypes.Find({NegativeValueType, PositiveValueType});
    if (!ReferenceType)
    {
        TURef<CReferenceType> NewReferenceType = TURef<CReferenceType>::New(*this, NegativeValueType, PositiveValueType);
        ReferenceType = NewReferenceType;
        _ReferenceTypes.Add(Move(NewReferenceType));
    }
    return *ReferenceType;
}

COptionType& CSemanticProgram::GetOrCreateOptionType(const CTypeBase* ValueType)
{
    ULANG_ASSERTF(ValueType, "Unexpected null value type for option type");
    COptionType* OptionType = _OptTypes.Find(ValueType);
    if (!OptionType)
    {
        TURef<COptionType> NewOptionType = TURef<COptionType>::New(*this, ValueType);
        OptionType = NewOptionType;
        _OptTypes.Add(Move(NewOptionType));
    }
    return *OptionType;
}

CTypeType& CSemanticProgram::GetOrCreateTypeType(const CTypeBase* NegativeType, const CTypeBase* PositiveType)
{
    ULANG_ASSERTF(NegativeType, "Unexpected null value type for negative type");
    ULANG_ASSERTF(PositiveType, "Unexpected null value type for positive type");

    CTypeType* TypeType = _TypeTypes.Find({NegativeType, PositiveType});
    if (!TypeType)
    {
        TURef<CTypeType> NewTypeType = TURef<CTypeType>::New(*this, NegativeType, PositiveType);
        TypeType = NewTypeType;
        _TypeTypes.Add(Move(NewTypeType));
    }
    return *TypeType;
}

CTypeType& CSemanticProgram::GetOrCreateSubtypeType(const CTypeBase* NegativeType)
{
    return GetOrCreateTypeType(&_falseType, NegativeType);
}

CCastableType& CSemanticProgram::GetOrCreateCastableType(const CTypeBase& SuperType)
{
    ULANG_ASSERT(!SuperType.AsFlowType());
    ULANG_ASSERT(!SuperType.GetNormalType().IsA<CCastableType>());
    CCastableType* CastableType = _CastableTypes.Find({&SuperType});
    if (!CastableType)
    {
        TURef<CCastableType> NewCastableType = TURef<CCastableType>::New(*this, SuperType);
        CastableType = NewCastableType;
        _CastableTypes.Add(Move(NewCastableType));
    }
    return *CastableType;
}

CConcreteType& CSemanticProgram::GetOrCreateConcreteType(const CTypeBase& SuperType)
{
    ULANG_ASSERT(!SuperType.AsFlowType());
    ULANG_ASSERT(!SuperType.GetNormalType().IsA<CConcreteType>());
    CConcreteType* ConcreteType = _ConcreteTypes.Find({ &SuperType });
    if (!ConcreteType)
    {
        TURef<CConcreteType> NewConcreteType = TURef<CConcreteType>::New(*this, SuperType);
        ConcreteType = NewConcreteType;
        _ConcreteTypes.Add(Move(NewConcreteType));
    }
    return *ConcreteType;
}

CTupleType& CSemanticProgram::GetOrCreateTupleType(CTupleType::ElementArray&& Elements)
{
    return GetOrCreateTupleType(Move(Elements), Elements.Num());
}

CTupleType& CSemanticProgram::GetOrCreateTupleType(CTupleType::ElementArray&& Elements, int32_t FirstNamedIndex)
{
    ULANG_ASSERT(FirstNamedIndex >= 0 && FirstNamedIndex <= Elements.Num());

    if (!Elements.Num())
    {
        return _EmptyTupleType;
    }

	for (const CTypeBase* Element : Elements)
	{
		ULANG_ASSERTF(Element, "Unexpected null element type for tuple type");
	}

	const CTypeBase* const FirstElementType = Elements[0];

	CTypeBase::CUniqueTupleTypeWithPointeeEquality Temp(*this, Move(Elements), FirstNamedIndex);

	return FirstElementType->_TupleTypesStartingWithThisType.FindOrInsert(Move(Temp));
}

CNamedType& CSemanticProgram::GetOrCreateNamedType(CSymbol Name, const CTypeBase* ValueType, bool HasValue)
{
    CNamedType* Result = _NamedTypes.Find({Name, ValueType, HasValue});
    if (!Result)
    {
        TURef<CNamedType> NamedType = TURef<CNamedType>::New(
            *this,
            Name,
            ValueType,
            HasValue);
        Result = NamedType.Get();
        _NamedTypes.Add(Move(NamedType));
    }
    return *Result;
}

const CFunctionType& CSemanticProgram::GetOrCreateFunctionType(
    const CTypeBase& ParamsType,
    const CTypeBase& ReturnType,
    SEffectSet Effects,
    bool bClosed,
    TArray<const CTypeVariable*> TypeVariables,
    bool bImplicitlySpecialized)
{
	CTypeBase::CUniqueFunctionTypeWithPointeeEquality Temp(*this,
		ParamsType,
		ReturnType,
		Effects,
		bClosed,
		Move(TypeVariables),
		bImplicitlySpecialized);

	return ParamsType._FunctionTypesWithThisParameterType.FindOrInsert(Move(Temp));
}

const CIntType& CSemanticProgram::GetOrCreateConstrainedIntType(FIntOrNegativeInfinity Min, FIntOrPositiveInfinity Max)
{
    if (const CIntType* PreexistingConstrainedInt = _ConstrainedIntTypes.Find(CIntType::Key{ Min, Max }))
    {
        return *PreexistingConstrainedInt;
    }

    const int32_t TypeIndex = _ConstrainedIntTypes.AddNew(*this, Min, Max);
    return *_ConstrainedIntTypes[TypeIndex];
}

const CFloatType& CSemanticProgram::GetOrCreateConstrainedFloatType(double Min, double Max)
{
    int64_t MinRanking = CMath::FloatRanking(Min);
    int64_t MaxRanking = CMath::FloatRanking(Max);
    if (const CFloatType* PreexistingType = _ConstrainedFloatTypes.Find(CFloatType::Key{ MinRanking, MaxRanking }))
    {
        return *PreexistingType;
    }

    const int32_t TypeIndex = _ConstrainedFloatTypes.AddNew(*this, Min, Max, MinRanking, MaxRanking);
    return *_ConstrainedFloatTypes[TypeIndex];
}

CFlowType& CSemanticProgram::CreateFlowType(ETypePolarity Polarity)
{
    switch (Polarity)
    {
    case ETypePolarity::Positive:
        return CreatePositiveFlowType();
    case ETypePolarity::Negative:
        return CreateNegativeFlowType();
    default:
        ULANG_UNREACHABLE();
    }
}

CFlowType& CSemanticProgram::CreateFlowType(ETypePolarity Polarity, const CTypeBase* Child)
{
    int32_t I = _FlowTypes.AddNew(*this, Polarity, Child);
    return *_FlowTypes[I];
}

CInstantiatedClass& CSemanticProgram::CreateInstantiatedClass(const CClass& Class, ETypePolarity Polarity, TArray<STypeVariableSubstitution> Arguments)
{
    int32_t I = _InstantiatedClasses.AddNew(*this, Class, Polarity, Move(Arguments));
    return *_InstantiatedClasses[I];
}

CSemanticProgram::SExplicitTypeParam CSemanticProgram::CreateExplicitTypeParam(
    CFunction* Function,
    CSymbol DataName,
    CSymbol TypeName,
    CSymbol NegativeTypeName,
    const CTypeType* Type)
{
    // See `SemanticTypeUtils::Instantiate` and `CSemanticAnalyzerImpl::AnalyzeParam`
    // for details of the encoding of explicit type parameters as implicit type
    // parameters.
    TSRef<CTypeVariable> TypeVariable = Function->CreateTypeVariable(
        TypeName,
        Type,
        Type);

    CTypeType& NegativeTypeVariableType = GetOrCreateTypeType(&_falseType, TypeVariable.Get());
    TSRef<CTypeVariable> NegativeTypeVariable = Function->CreateTypeVariable(
        NegativeTypeName,
        &NegativeTypeVariableType,
        &NegativeTypeVariableType);

    CTypeType& DataDefinitionType = GetOrCreateTypeType(
        NegativeTypeVariable.Get(),
        NegativeTypeVariable.Get());
    TSRef<CDataDefinition> DataDefinition = Function->CreateDataDefinition(
        DataName,
        &DataDefinitionType);
    DataDefinition->_NegativeType = &DataDefinitionType;

    DataDefinition->_ImplicitParam = TypeVariable.Get();
    TypeVariable->_ExplicitParam = DataDefinition.Get();
    TypeVariable->_NegativeTypeVariable = NegativeTypeVariable;
    NegativeTypeVariable->_ExplicitParam = DataDefinition.Get();

    return {DataDefinition.Get(), TypeVariable.Get(), NegativeTypeVariable.Get()};
}

void CSemanticProgram::AddStandardAccessLevelAttributes(CAttributable* NewAccessLevel) const
{
    NewAccessLevel->AddAttributeClass(_attributeScopeModule);
    NewAccessLevel->AddAttributeClass(_attributeScopeClass);
    NewAccessLevel->AddAttributeClass(_attributeScopeStruct);
    NewAccessLevel->AddAttributeClass(_attributeScopeFunction);
    NewAccessLevel->AddAttributeClass(_attributeScopeData);
    NewAccessLevel->AddAttributeClass(_attributeScopeEnum);
    NewAccessLevel->AddAttributeClass(_attributeScopeEnumerator);
    NewAccessLevel->AddAttributeClass(_attributeScopeAttributeClass);
    NewAccessLevel->AddAttributeClass(_attributeScopeInterface);
    NewAccessLevel->AddAttributeClass(_attributeScopeName);
    NewAccessLevel->AddAttributeClass(_attributeScopeTypeDefinition);
    NewAccessLevel->AddAttributeClass(_attributeScopeClassMacro);
    NewAccessLevel->AddAttributeClass(_attributeScopeStructMacro);
    NewAccessLevel->AddAttributeClass(_attributeScopeInterfaceMacro);
    NewAccessLevel->AddAttributeClass(_attributeScopeEnumMacro);
    NewAccessLevel->AddAttributeClass(_attributeScopeVar);
    NewAccessLevel->AddAttributeClass(_attributeScopeSpecifier);
    NewAccessLevel->AddAttributeClass(_attributeScopeScopedDefinition);
}

void CSemanticProgram::PopulateCoreAPI()
{
    //~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // Ensure set up.
    if (!_Symbols)
    {
        Initialize();
    }

    if (_VerseModule)
    {
        return;
    }

    _GeneralCompatConstraintRoot = TSRef<CCompatConstraintRoot>::New(*this);
    _PersistenceCompatConstraintRoot = TSRef<CCompatConstraintRoot>::New(*this);
    _PersistenceSoftCompatConstraintRoot = TSRef<CCompatConstraintRoot>::New(*this);

    _BuiltInPackage = TSRef<CAstPackage>::New(
        "$BuiltIn",
        "/Verse.org",
        EVerseScope::PublicAPI,
        EPackageRole::External,
        Verse::Version::LatestStable,
        VerseFN::UploadedAtFNVersion::Latest,
        false, // bAllowNative
        false, // bTreatDefinitionsAsImplicit
        true,  // bAllowExperimental
        false  // bEnableVNI
        );

    //~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // Create and cache built-in types

    auto MakeBuiltInModule = [&](const char* Name, CModulePart* ParentScope) -> CModulePart&
    {
        CScope* ModuleParentScope = ParentScope ? static_cast<CScope*>(ParentScope->GetModule()) : this;
        CModule& Module = ModuleParentScope->CreateModule(GetSymbols()->AddChecked(Name));
        Module.SetAccessLevel({ SAccessLevel::EKind::Public });

        CModulePart& ModulePart = Module.CreatePart(ParentScope, true);
        ModulePart.SetAstPackage(_BuiltInPackage.Get());
        return ModulePart;
    };

    CModulePart& VerseDotOrgModuleBuiltInPart = MakeBuiltInModule("Verse.org", nullptr);
    CModulePart& VerseModuleBuiltInPart = MakeBuiltInModule("Verse", &VerseDotOrgModuleBuiltInPart);
    CModulePart& NativeModuleBuiltInPart = MakeBuiltInModule("Native", &VerseDotOrgModuleBuiltInPart);

    _BuiltInPackage->_RootModule = &VerseDotOrgModuleBuiltInPart;
    _VerseModule = VerseModuleBuiltInPart.GetModule();

    AddUsingScope(_VerseModule);

    _GeneralCompatConstraintRoot->AddUsingScope(_VerseModule);
    _PersistenceCompatConstraintRoot->AddUsingScope(_VerseModule);
    _PersistenceSoftCompatConstraintRoot->AddUsingScope(_VerseModule);

    _typeType = &GetOrCreateTypeType(&_falseType, &_anyType);

    _intType = &GetOrCreateConstrainedIntType(FIntOrNegativeInfinity::Infinity(), FIntOrPositiveInfinity::Infinity());
    _floatType = &GetOrCreateConstrainedFloatType(-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN());

    // Create type aliases for the global types that are accessible by users.
    auto CreateGlobalTypeAlias = [&](const CTypeBase* Type, const char* NameOverride = nullptr) -> CTypeAlias*
    {
        CSymbol Name = _Symbols->AddChecked(NameOverride ? NameOverride : Type->AsCode());
        CTypeAlias* TypeAlias = VerseModuleBuiltInPart.CreateTypeAlias(Name);
        TypeAlias->InitType(Type, Type);
        TypeAlias->SetAccessLevel({SAccessLevel::EKind::Public});
        return TypeAlias;
    };
    _falseAlias = CreateGlobalTypeAlias(&_falseType);
    _trueAlias = CreateGlobalTypeAlias(&_trueType);
    _voidAlias = CreateGlobalTypeAlias(&_voidType);
    _anyAlias = CreateGlobalTypeAlias(&_anyType);
    _comparableAlias = CreateGlobalTypeAlias(&_comparableType);
    _logicAlias = CreateGlobalTypeAlias(&_logicType);
    _intAlias = CreateGlobalTypeAlias(_intType);
    _floatAlias = CreateGlobalTypeAlias(_floatType);
    _rationalAlias = CreateGlobalTypeAlias(&_rationalType);
    _char8Alias = CreateGlobalTypeAlias(&_char8Type);
    _char32Alias = CreateGlobalTypeAlias(&_char32Type);
    _stringAlias = CreateGlobalTypeAlias(&GetOrCreateArrayType(&_char8Type), "string");

    _typeAlias = CreateGlobalTypeAlias(_typeType);

    _DefaultUnknownType.SetNew(_Symbols->AddChecked("unknown"), VerseModuleBuiltInPart);

    //~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // Populate attributes
    
    // TODO-Verse: Consider - C# attributes have `Attribute` suffix though allow just the root. So `nativeAttribute` class would allow `[native]`.
    // Could use prefix which would ensure starting with capital: `Attr_native`
    
    auto CreateAttributeClass = [&](CModulePart& ParentScope, const char* Name, CClass* SuperClass = nullptr, SAccessLevel AccessLevel = SAccessLevel::EKind::Public) -> CClass*
    {
        CClass* Class = &ParentScope.CreateClass(_Symbols->AddChecked(Name), SuperClass);
        Class->_ConstructorEffects = EffectSets::Computes;
        Class->SetAccessLevel(AccessLevel);
        Class->SetInheritanceInitialized();
        return Class;
    };
    _attributeClass  = CreateAttributeClass(VerseModuleBuiltInPart, "attribute", nullptr, SAccessLevel::EKind::EpicInternal);
    {
        _attributeScopeAttribute      = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_attribute", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeSpecifier      = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_specifier", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeModule         = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_module", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeClass          = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_class", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeStruct         = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_struct", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeData           = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_data", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeFunction       = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_function", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeEnum           = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_enum", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeEnumerator     = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_enumerator", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeAttributeClass = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_attribclass", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeInterface      = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_interface", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeIdentifier     = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_identifier", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeExpression     = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_expression", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeClassMacro     = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_classmacro", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeStructMacro    = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_structmacro", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeInterfaceMacro = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_interfacemacro", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeEnumMacro      = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_enummacro", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeVar            = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_var", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeName           = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_name", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeEffect         = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_effect", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeTypeDefinition = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_typedefinition", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _attributeScopeScopedDefinition = CreateAttributeClass(VerseModuleBuiltInPart, "attribscope_scopeddefinition", _attributeClass, SAccessLevel::EKind::EpicInternal);
        _customAttributeHandler       = CreateAttributeClass(VerseModuleBuiltInPart, "customattribhandler", _attributeClass, SAccessLevel::EKind::EpicInternal);

        auto AddAttribScopeAttributes = [&](CClass* Class) -> void
        {
            Class->AddAttributeClass(_attributeScopeAttributeClass);
            Class->AddAttributeClass(_attributeScopeAttribute);
        };

        AddAttribScopeAttributes(_attributeScopeAttribute);
        AddAttribScopeAttributes(_attributeScopeSpecifier);
        AddAttribScopeAttributes(_attributeScopeModule);
        AddAttribScopeAttributes(_attributeScopeClass);
        AddAttribScopeAttributes(_attributeScopeStruct);
        AddAttribScopeAttributes(_attributeScopeData);
        AddAttribScopeAttributes(_attributeScopeFunction);
        AddAttribScopeAttributes(_attributeScopeEnum);
        AddAttribScopeAttributes(_attributeScopeEnumerator);
        AddAttribScopeAttributes(_attributeScopeAttributeClass);
        AddAttribScopeAttributes(_attributeScopeInterface);
        AddAttribScopeAttributes(_attributeScopeIdentifier);
        AddAttribScopeAttributes(_attributeScopeExpression);
        AddAttribScopeAttributes(_attributeScopeClassMacro);
        AddAttribScopeAttributes(_attributeScopeStructMacro);
        AddAttribScopeAttributes(_attributeScopeInterfaceMacro);
        AddAttribScopeAttributes(_attributeScopeEnumMacro);
        AddAttribScopeAttributes(_attributeScopeName);
        AddAttribScopeAttributes(_attributeScopeEffect);
        AddAttribScopeAttributes(_attributeScopeTypeDefinition);
        AddAttribScopeAttributes(_attributeScopeScopedDefinition);
        AddAttribScopeAttributes(_customAttributeHandler);
    }
    _abstractClass = CreateAttributeClass(VerseModuleBuiltInPart, "abstract", _attributeClass);
    {
        _abstractClass->AddAttributeClass(_attributeScopeClassMacro);
        _abstractClass->AddAttributeClass(_attributeScopeClass);
        _abstractClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _finalClass = CreateAttributeClass(VerseModuleBuiltInPart, "final", _attributeClass);
    {
        // It's a bit of a hack that the classmacro scope needs to be used together with the name scope. This is to deal with the
        // fact that final is otherwise used with names.
        _finalClass->AddAttributeClass(_attributeScopeFunction);
        _finalClass->AddAttributeClass(_attributeScopeData);
        _finalClass->AddAttributeClass(_attributeScopeClass);
        _finalClass->AddAttributeClass(_attributeScopeClassMacro);
        _finalClass->AddAttributeClass(_attributeScopeName);
        _finalClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _concreteClass = CreateAttributeClass(VerseModuleBuiltInPart, "concrete", _attributeClass);
    {
        _concreteClass->AddAttributeClass(_attributeScopeClass);
        _concreteClass->AddAttributeClass(_attributeScopeClassMacro);
        _concreteClass->AddAttributeClass(_attributeScopeStruct);
        _concreteClass->AddAttributeClass(_attributeScopeStructMacro);
        _concreteClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _uniqueClass = CreateAttributeClass(VerseModuleBuiltInPart, "unique", _attributeClass);
    {
        _uniqueClass->AddAttributeClass(_attributeScopeClass);
        _uniqueClass->AddAttributeClass(_attributeScopeClassMacro);
        _uniqueClass->AddAttributeClass(_attributeScopeInterface);
        _uniqueClass->AddAttributeClass(_attributeScopeInterfaceMacro);
        _uniqueClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _intrinsicClass = CreateAttributeClass(VerseModuleBuiltInPart, "intrinsic", _attributeClass, SAccessLevel::EKind::Private);
    {
        _intrinsicClass->AddAttributeClass(_attributeScopeFunction);
        _intrinsicClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _nativeClass = CreateAttributeClass(VerseModuleBuiltInPart, "native", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _nativeClass->AddAttributeClass(_attributeScopeClass);
        _nativeClass->AddAttributeClass(_attributeScopeStruct);
        _nativeClass->AddAttributeClass(_attributeScopeFunction);
        _nativeClass->AddAttributeClass(_attributeScopeData);
        _nativeClass->AddAttributeClass(_attributeScopeEnum);
        _nativeClass->AddAttributeClass(_attributeScopeEnumerator);
        _nativeClass->AddAttributeClass(_attributeScopeAttributeClass);
        _nativeClass->AddAttributeClass(_attributeScopeInterface);
        _nativeClass->AddAttributeClass(_attributeScopeName);
        _nativeClass->AddAttributeClass(_attributeScopeTypeDefinition);
        _nativeClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _nativeCallClass = CreateAttributeClass(VerseModuleBuiltInPart, "native_callable", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _nativeCallClass->AddAttributeClass(_attributeScopeFunction);
        _nativeCallClass->AddAttributeClass(_attributeScopeName);
        _nativeCallClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _castableClass = CreateAttributeClass(VerseModuleBuiltInPart, "castable", _attributeClass);
    {
        _castableClass->AddAttributeClass(_attributeScopeClass);
        _castableClass->AddAttributeClass(_attributeScopeClassMacro);
        _castableClass->AddAttributeClass(_attributeScopeInterface);
        _castableClass->AddAttributeClass(_attributeScopeInterfaceMacro);
    }
    _constructorClass = CreateAttributeClass(VerseModuleBuiltInPart, "constructor", _attributeClass);
    {
        _constructorClass->AddAttributeClass(_attributeScopeFunction);
        _constructorClass->AddAttributeClass(_attributeScopeName);
        _constructorClass->AddAttributeClass(_attributeScopeIdentifier);
        _constructorClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _finalSuperBaseClass = CreateAttributeClass(VerseModuleBuiltInPart, "final_super_base", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        // final_super_base only applies to class and interface declarations
        _finalSuperBaseClass->AddAttributeClass(_attributeScopeClass);
        _finalSuperBaseClass->AddAttributeClass(_attributeScopeClassMacro);
        _finalSuperBaseClass->AddAttributeClass(_attributeScopeInterface);
        _finalSuperBaseClass->AddAttributeClass(_attributeScopeInterfaceMacro);
    }
    _finalSuperClass = CreateAttributeClass(VerseModuleBuiltInPart, "final_super", _attributeClass);
    {
        // direct only applies to class declarations
        _finalSuperClass->AddAttributeClass(_attributeScopeClass);
        _finalSuperClass->AddAttributeClass(_attributeScopeClassMacro);
    }
    _overrideClass = CreateAttributeClass(VerseModuleBuiltInPart, "override", _attributeClass);
    {
        _overrideClass->AddAttributeClass(_attributeScopeFunction);
        _overrideClass->AddAttributeClass(_attributeScopeData);
        _overrideClass->AddAttributeClass(_attributeScopeName);
        _overrideClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _openClass = CreateAttributeClass(VerseModuleBuiltInPart, "open", _attributeClass);
    {
        _openClass->AddAttributeClass(_attributeScopeEnum);
        _openClass->AddAttributeClass(_attributeScopeEnumMacro);
    }
    _closedClass = CreateAttributeClass(VerseModuleBuiltInPart, "closed", _attributeClass);
    {
        _closedClass->AddAttributeClass(_attributeScopeFunction);
        _closedClass->AddAttributeClass(_attributeScopeEnum);
        _closedClass->AddAttributeClass(_attributeScopeEnumMacro);
        _closedClass->AddAttributeClass(_attributeScopeEffect);
        _closedClass->AddAttributeClass(_attributeScopeSpecifier);
    }

    auto MakeEffectAttributeClass = [&](const char* Name, SAccessLevel AccessLevel = SAccessLevel::EKind::Public) -> CClass*
    {
        CClass* Result = CreateAttributeClass(VerseModuleBuiltInPart, Name, _attributeClass, AccessLevel);
        Result->AddAttributeClass(_attributeScopeFunction);
        Result->AddAttributeClass(_attributeScopeClass);
        Result->AddAttributeClass(_attributeScopeInterface);
        Result->AddAttributeClass(_attributeScopeStruct);
        Result->AddAttributeClass(_attributeScopeAttributeClass);
        Result->AddAttributeClass(_attributeScopeEffect);
        Result->AddAttributeClass(_attributeScopeSpecifier);
        return Result;
    };
    auto MakeAccessLevelAttributeClass = [&](const char* Name, SAccessLevel AccessLevel = SAccessLevel::EKind::Public) -> CClass*
    {
        CClass* Result = CreateAttributeClass(VerseModuleBuiltInPart, Name, _attributeClass, AccessLevel);
        AddStandardAccessLevelAttributes(&Result->GetAttributes());
        return Result;
    };

    _suspendsClass         = MakeEffectAttributeClass("suspends");
    _decidesClass          = MakeEffectAttributeClass("decides");
    _variesClassDeprecated = MakeEffectAttributeClass("varies");
    _computesClass         = MakeEffectAttributeClass("computes");
    _convergesClass        = MakeEffectAttributeClass("converges");
    _transactsClass        = MakeEffectAttributeClass("transacts");
    _readsClass            = MakeEffectAttributeClass("reads");
    _writesClass           = MakeEffectAttributeClass("writes");
    _allocatesClass        = MakeEffectAttributeClass("allocates");
    _predictsClass         = MakeEffectAttributeClass("predicts", SAccessLevel::EKind::EpicInternal);

    _publicClass       = MakeAccessLevelAttributeClass("public");
    _privateClass      = MakeAccessLevelAttributeClass("private");
    _protectedClass    = MakeAccessLevelAttributeClass("protected");
    _internalClass     = MakeAccessLevelAttributeClass("internal");
    _scopedClass       = MakeAccessLevelAttributeClass("scoped");
    _epicInternalClass = MakeAccessLevelAttributeClass("epic_internal", SAccessLevel::EKind::EpicInternal);

    _expose_to_web_data_sync_service_reads = CreateAttributeClass(
        VerseModuleBuiltInPart,
        "expose_to_web_data_sync_service_reads",
        _attributeClass,
        SAccessLevel::EKind::EpicInternal);
    _expose_to_web_data_sync_service_reads->AddAttributeClass(_attributeScopeData);
    _expose_to_web_data_sync_service_reads->AddAttributeClass(_attributeScopeAttribute);

    _expose_to_web_data_sync_service_writes = CreateAttributeClass(
        VerseModuleBuiltInPart,
        "expose_to_web_data_sync_service_writes",
        _attributeClass,
        SAccessLevel::EKind::EpicInternal);
    _expose_to_web_data_sync_service_writes->AddAttributeClass(_attributeScopeData);
    _expose_to_web_data_sync_service_writes->AddAttributeClass(_attributeScopeAttribute);

    PopulateEffectDescriptorTable();

    _localizes = CreateAttributeClass(VerseModuleBuiltInPart, "localizes", _attributeClass, SAccessLevel::EKind::Public);
    {
        _localizes->AddAttributeClass(_attributeScopeName);
        _localizes->AddAttributeClass(_attributeScopeData);
        _localizes->AddAttributeClass(_attributeScopeSpecifier);
        _localizes->AddAttributeClass(_attributeScopeFunction);
    }

    _ignore_unreachable = CreateAttributeClass(VerseModuleBuiltInPart, "ignore_unreachable", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _ignore_unreachable->AddAttributeClass(_attributeScopeExpression);
        _ignore_unreachable->AddAttributeClass(_attributeScopeAttribute);
    }

    _availableClass = CreateAttributeClass(NativeModuleBuiltInPart, "available", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _availableClass->AddAttributeClass(_attributeScopeClass);
        _availableClass->AddAttributeClass(_attributeScopeStruct);
        _availableClass->AddAttributeClass(_attributeScopeData);
        _availableClass->AddAttributeClass(_attributeScopeFunction);
        _availableClass->AddAttributeClass(_attributeScopeEnum);
        _availableClass->AddAttributeClass(_attributeScopeEnumerator);
        _availableClass->AddAttributeClass(_attributeScopeInterface);
        _availableClass->AddAttributeClass(_attributeScopeAttribute);
        _availableClass->AddAttributeClass(_attributeScopeTypeDefinition);
        // TODO: Modules are unique in that multiple modules with the same name are coalesced (CModulePart),
        // TODO: but the attributes are not combined in a meaningful way. We can't support that until the 
        // TODO: module-parts can retain their own @available versioning.
        _availableClass->AddAttributeClass(_attributeScopeModule);

        TSPtr<CDataDefinition> availableMinUploadedAtFNVersion = _availableClass->CreateDataDefinition(_IntrinsicSymbols._MinUploadedAtFNVersion, _intType);
        availableMinUploadedAtFNVersion->_NegativeType = _intType;
        availableMinUploadedAtFNVersion->SetAccessLevel(SAccessLevel(SAccessLevel::EKind::Public));
        availableMinUploadedAtFNVersion->SetHasInitializer();
    }

    _experimentalClass = CreateAttributeClass(VerseModuleBuiltInPart, "experimental", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _experimentalClass->AddAttributeClass(_attributeScopeClass);
        _experimentalClass->AddAttributeClass(_attributeScopeStruct);
        _experimentalClass->AddAttributeClass(_attributeScopeData);
        _experimentalClass->AddAttributeClass(_attributeScopeFunction);
        _experimentalClass->AddAttributeClass(_attributeScopeEnum);
        _experimentalClass->AddAttributeClass(_attributeScopeEnumerator);
        _experimentalClass->AddAttributeClass(_attributeScopeInterface);
        _experimentalClass->AddAttributeClass(_attributeScopeTypeDefinition);
        _experimentalClass->AddAttributeClass(_attributeScopeAttribute);
    }

    _deprecatedClass = CreateAttributeClass(VerseModuleBuiltInPart, "deprecated", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _deprecatedClass->AddAttributeClass(_attributeScopeClass);
        _deprecatedClass->AddAttributeClass(_attributeScopeStruct);
        _deprecatedClass->AddAttributeClass(_attributeScopeData);
        _deprecatedClass->AddAttributeClass(_attributeScopeFunction);
        _deprecatedClass->AddAttributeClass(_attributeScopeEnum);
        _deprecatedClass->AddAttributeClass(_attributeScopeEnumerator);
        _deprecatedClass->AddAttributeClass(_attributeScopeInterface);
        _deprecatedClass->AddAttributeClass(_attributeScopeAttribute);
        _deprecatedClass->AddAttributeClass(_attributeScopeTypeDefinition);
        _deprecatedClass->AddAttributeClass(_attributeScopeModule);

        // Optional Message field — supports `@deprecated{Message := "..."}` syntax. Bare `@deprecated` continues to work.
        TSPtr<CDataDefinition> deprecatedMessage = _deprecatedClass->CreateDataDefinition(_IntrinsicSymbols._Message, _stringAlias->GetType());
        deprecatedMessage->_NegativeType = _stringAlias->GetType();
        deprecatedMessage->SetAccessLevel(SAccessLevel(SAccessLevel::EKind::Public));
        deprecatedMessage->SetHasInitializer();

        // Optional DiscontinuedAtFNVersion field — when set, uses from a project at or above this version
        // are upgraded from the warning to a hard compile error. Setting it requires Message to be set,
        // so authors are forced to provide migration guidance alongside the publish-blocking enforcement.
        TSPtr<CDataDefinition> deprecatedDiscontinuedAtFNVersion = _deprecatedClass->CreateDataDefinition(_IntrinsicSymbols._DiscontinuedAtFNVersion, _intType);
        deprecatedDiscontinuedAtFNVersion->_NegativeType = _intType;
        deprecatedDiscontinuedAtFNVersion->SetAccessLevel(SAccessLevel(SAccessLevel::EKind::Public));
        deprecatedDiscontinuedAtFNVersion->SetHasInitializer();
    }

    _persistentClass = CreateAttributeClass(VerseModuleBuiltInPart, "persistent", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _persistentClass->AddAttributeClass(_attributeScopeClass);
        _persistentClass->AddAttributeClass(_attributeScopeClassMacro);
        _persistentClass->AddAttributeClass(_attributeScopeStruct);
        _persistentClass->AddAttributeClass(_attributeScopeStructMacro);
        _persistentClass->AddAttributeClass(_attributeScopeSpecifier);
    }

    _persistableClass = CreateAttributeClass(VerseModuleBuiltInPart, "persistable", _attributeClass, SAccessLevel::EKind::Public);
    {
        _persistableClass->AddAttributeClass(_attributeScopeClass);
        _persistableClass->AddAttributeClass(_attributeScopeClassMacro);
        _persistableClass->AddAttributeClass(_attributeScopeStruct);
        _persistableClass->AddAttributeClass(_attributeScopeStructMacro);
        _persistableClass->AddAttributeClass(_attributeScopeEnum);
        _persistableClass->AddAttributeClass(_attributeScopeEnumMacro);
        _persistableClass->AddAttributeClass(_attributeScopeSpecifier);
    }

    _uhtComparableClass = CreateAttributeClass(VerseModuleBuiltInPart, "uht_comparable", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _uhtComparableClass->AddAttributeClass(_attributeScopeStruct);
        _uhtComparableClass->AddAttributeClass(_attributeScopeStructMacro);
    }

    _moduleScopedVarWeakMapKeyClass = CreateAttributeClass(VerseModuleBuiltInPart, "module_scoped_var_weak_map_key", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _moduleScopedVarWeakMapKeyClass->AddAttributeClass(_attributeScopeClass);
        _moduleScopedVarWeakMapKeyClass->AddAttributeClass(_attributeScopeClassMacro);
        _moduleScopedVarWeakMapKeyClass->AddAttributeClass(_attributeScopeSpecifier);
    }

    _rtfmAlwaysOpen = CreateAttributeClass(VerseModuleBuiltInPart, "rtfm_always_open", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _rtfmAlwaysOpen->AddAttributeClass(_attributeScopeFunction);
    }

    _vmNoEffectToken = CreateAttributeClass(VerseModuleBuiltInPart, "vm_no_effect_token", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _vmNoEffectToken->AddAttributeClass(_attributeScopeFunction);
    }

    _getterClass = CreateAttributeClass(VerseModuleBuiltInPart, "getter_attribute", _attributeClass, SAccessLevel::EKind::EpicInternal);

    {
        _getterClass->AddAttributeClass(_attributeScopeData);
        _getterClass->AddAttributeClass(_attributeScopeName);
        _getterClass->AddAttributeClass(_attributeScopeSpecifier);
    }
    _setterClass = CreateAttributeClass(VerseModuleBuiltInPart, "setter_attribute", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _setterClass->AddAttributeClass(_attributeScopeData);
        _setterClass->AddAttributeClass(_attributeScopeName);
        _setterClass->AddAttributeClass(_attributeScopeSpecifier);
    }

    {
        _predictsClass->AddAttributeClass(_attributeScopeData);
        _predictsClass->AddAttributeClass(_attributeScopeName);
        _predictsClass->AddAttributeClass(_attributeScopeSpecifier);
    }

    _predictsExternClass = CreateAttributeClass(VerseModuleBuiltInPart, "predicts_extern", _attributeClass, SAccessLevel::EKind::EpicInternal);
    {
        _predictsExternClass->AddAttributeClass(_attributeScopeData);
    }

    // TODO-Verse: Likely future attributes:
    // - [deprecated] - gives warning when used

    //~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // Populate intrinsic operators

    const CSymbol ValName = _Symbols->AddChecked("Value");
    const CSymbol LhsName = _Symbols->AddChecked("Lhs");
    const CSymbol RhsName = _Symbols->AddChecked("Rhs");

    struct STypedName
    {
        CSymbol Name;
        const CTypeBase* Type;
    };

    auto CreateFunction = [this, &VerseModuleBuiltInPart](CSymbol FunctionName, std::initializer_list<STypedName> Params, auto&&... Args) -> CFunction*
    {
        TSRef<CFunction> NewFunction = VerseModuleBuiltInPart.CreateFunction(FunctionName);
        const CTypeBase* ParamsType;
        std::size_t NumParams = Params.size();
        if (NumParams == 1)
        {
            ParamsType = Params.begin()->Type;
        }
        else
        {
            CTupleType::ElementArray ParamTypes;
            ParamTypes.Reserve(static_cast<int32_t>(NumParams));
            for (const STypedName& Param : Params)
            {
                ParamTypes.Add(Param.Type);
            }
            ParamsType = &GetOrCreateTupleType(Move(ParamTypes));
        }
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            *ParamsType,
            uLang::ForwardArg<decltype(Args)>(Args)...);
        TArray<CDataDefinition*> ParamDataDefinitions;
        ParamDataDefinitions.Reserve(static_cast<int32_t>(NumParams));
        for (const STypedName& Param : Params)
        {
            TSRef<CDataDefinition> ParamDataDefinition = NewFunction->CreateDataDefinition(Param.Name);
            ParamDataDefinition->SetType(Param.Type);
            ParamDataDefinitions.Add(ParamDataDefinition.Get());
        }
        NewFunction->_NegativeType = &FunctionType;
        NewFunction->_Signature = SSignature(
            FunctionType,
            Move(ParamDataDefinitions));
        NewFunction->SetAccessLevel({SAccessLevel::EKind::Public});
        return NewFunction.Get();
    };

    auto&& CreateIntrinsicFunction = [this, &CreateFunction](CSymbol FunctionName, std::initializer_list<STypedName> Params, auto&&... Args) -> CFunction* {
			CFunction* NewFunction = CreateFunction(FunctionName, Params, Args...); 
			NewFunction->AddAttributeClass(_intrinsicClass);
			return NewFunction;
		};

    // Create all the effects sets we use in intrinsics here and assert if any of them are technically illegal (ie. couldn't be created from Verse code)
    SEffectSet ConvergesEffectSet             = ConvertEffectClassesToEffectSet({ _convergesClass, _predictsClass },             EffectSets::FunctionDefault).GetValue();
    SEffectSet ConvergesDecidesEffectSet      = ConvertEffectClassesToEffectSet({ _convergesClass, _decidesClass, _predictsClass }, EffectSets::FunctionDefault).GetValue();
    SEffectSet ConvergesReadsDecidesPredictsEffectSet = ConvertEffectClassesToEffectSet({ _convergesClass, _readsClass, _decidesClass, _predictsClass }, EffectSets::FunctionDefault).GetValue();
    SEffectSet ConvergesReadsDecidesEffectSet = ConvertEffectClassesToEffectSet({ _convergesClass, _readsClass, _decidesClass }, EffectSets::FunctionDefault).GetValue();
    SEffectSet ComputesEffectSet              = ConvertEffectClassesToEffectSet({ _computesClass },                              EffectSets::FunctionDefault).GetValue();
    SEffectSet TransactsEffectSet             = ConvertEffectClassesToEffectSet({ _transactsClass },                             EffectSets::FunctionDefault).GetValue();
    SEffectSet TransactsPredictsEffectSet     = ConvertEffectClassesToEffectSet({ _transactsClass, _predictsClass },             EffectSets::FunctionDefault).GetValue();
    SEffectSet TransactsDecidesEffectSet      = ConvertEffectClassesToEffectSet({ _transactsClass, _decidesClass },              EffectSets::FunctionDefault).GetValue();
    SEffectSet TransactsDecidesPredictsEffectSet      = ConvertEffectClassesToEffectSet({ _transactsClass, _decidesClass, _predictsClass },              EffectSets::FunctionDefault).GetValue();

    // `FunctionName`(`LhsName`:t, `RhsName`:comparable where t:subtype(comparable)):t
    auto ComparableOp = [this, LhsName, RhsName, ConvergesDecidesEffectSet, &VerseModuleBuiltInPart](CSymbol FunctionName)
    {
        TSRef<CFunction> NewFunction = VerseModuleBuiltInPart.CreateFunction(FunctionName);
        TSRef<CTypeVariable> Type = NewFunction->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            &GetOrCreateTypeType(&_falseType, &_comparableType),
            &GetOrCreateTypeType(&_falseType, &_comparableType));
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({Type.Get(), &_comparableType}),
            *Type,
            ConvergesDecidesEffectSet,
            /*bClosed*/ false,
            {Type.Get()});
        NewFunction->_NegativeType = &FunctionType;
        NewFunction->_Signature = SSignature(FunctionType, {
            NewFunction->CreateDataDefinition(LhsName, Type.Get()),
            NewFunction->CreateDataDefinition(RhsName, &_comparableType)});
        NewFunction->SetAccessLevel({SAccessLevel::EKind::Public});
        NewFunction->AddAttributeClass(_intrinsicClass);
        return NewFunction.Get();
    };

    auto AddUnaryOp = [ValName, CreateIntrinsicFunction, ConvergesEffectSet, ConvergesDecidesEffectSet](const CTypeBase* OpType, const CSymbol& FunctionName, bool bFallible = false) -> CFunction*
    {
        return CreateIntrinsicFunction(
            FunctionName,
            /*Params*/ {{ValName, OpType}},
            /*ReturnType*/ *OpType,
            bFallible ? ConvergesDecidesEffectSet : ConvergesEffectSet);
    };

    auto AddBinaryOp = [LhsName, RhsName, CreateIntrinsicFunction, ConvergesEffectSet, ConvergesDecidesEffectSet](const CTypeBase* OpType, const CSymbol& FunctionName, bool bFallible = false) -> CFunction*
    {

        return CreateIntrinsicFunction(
            FunctionName,
            /*Params*/ {{LhsName, OpType}, {RhsName, OpType}},
            /*ReturnType*/ *OpType,
            bFallible ? ConvergesDecidesEffectSet : ConvergesEffectSet);
    };

    auto AddAsymmetricBinaryOp = [LhsName, RhsName, CreateIntrinsicFunction, ConvergesEffectSet, ConvergesDecidesEffectSet](const CTypeBase* LeftType, const CTypeBase* RightType, const CTypeBase* ResultType, const CSymbol& FunctionName, bool bFallible = false) -> CFunction*
    {
        return CreateIntrinsicFunction(
            FunctionName,
            /*Params*/ {{LhsName, LeftType}, {RhsName, RightType}},
            /*ReturnType*/ *ResultType,
            bFallible ? ConvergesDecidesEffectSet : ConvergesEffectSet);
    };

    auto AddAssignOp = [this, LhsName, RhsName, CreateIntrinsicFunction, TransactsDecidesPredictsEffectSet, TransactsPredictsEffectSet](const CTypeBase* OpType, const CSymbol& FunctionName, bool bFallible = false) -> CFunction*
    {
        const CTypeBase* ReferenceType = &GetOrCreateReferenceType(OpType, OpType);
        return CreateIntrinsicFunction(
            FunctionName,
            /*Params*/ {{LhsName, ReferenceType}, {RhsName, OpType}},
            /*ReturnType*/ *OpType,
            bFallible ? TransactsDecidesPredictsEffectSet : TransactsPredictsEffectSet);
    };

    auto AddIntDivide = [this, LhsName, RhsName, CreateIntrinsicFunction, ConvergesDecidesEffectSet]() -> CFunction*
    {
        return CreateIntrinsicFunction(
            _IntrinsicSymbols._OpNameDiv,
            /*Params =*/{{LhsName, _intType}, {RhsName, _intType}},
            /*ReturnType =*/_rationalType,
            ConvergesDecidesEffectSet);
    };

    auto AddRationalOp = [this, ValName, CreateIntrinsicFunction, ConvergesEffectSet](CSymbol FunctionName)
    {
        return CreateIntrinsicFunction(
            FunctionName,
            /*Params*/ {{ValName, &_rationalType}},
            /*ReturnType*/ *_intType,
            ConvergesEffectSet);
    };

    _ComparableEqualOp     = ComparableOp(_IntrinsicSymbols._OpNameEqual);
    _ComparableNotEqualOp  = ComparableOp(_IntrinsicSymbols._OpNameNotEqual);

    _IntNegateOp           = AddUnaryOp (_intType, _IntrinsicSymbols._OpNameNegate);
    _IntAddOp              = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameAdd);
    _IntSubtractOp         = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameSub);
    _IntMultiplyOp         = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameMul);
    _IntDivideOp           = AddIntDivide();
    _IntAddAssignOp        = AddAssignOp(_intType, _IntrinsicSymbols._OpNameAddRMW);
    _IntSubtractAssignOp   = AddAssignOp(_intType, _IntrinsicSymbols._OpNameSubRMW);
    _IntMultiplyAssignOp   = AddAssignOp(_intType, _IntrinsicSymbols._OpNameMulRMW);
    _IntAbs                = AddUnaryOp (_intType, _IntrinsicSymbols._FuncNameAbs);

    _IntGreaterOp          = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameGreater, true);
    _IntGreaterEqualOp     = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameGreaterEqual, true);
    _IntLessOp             = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameLess, true);
    _IntLessEqualOp        = AddBinaryOp(_intType, _IntrinsicSymbols._OpNameLessEqual, true);

    _MakeRationalFromInt   = CreateIntrinsicFunction(
        _Symbols->AddChecked("MakeRationalFromInt"),
        /*Params =*/{{ValName, _intType}},
        /*ReturnType =*/_rationalType,
        ConvergesEffectSet);
    _MakeRationalFromInt->SetAccessLevel({SAccessLevel::EKind::EpicInternal});
    _RationalCeil          = AddRationalOp(_IntrinsicSymbols._FuncNameCeil);
    _RationalFloor         = AddRationalOp(_IntrinsicSymbols._FuncNameFloor);

    _FloatNegateOp         = AddUnaryOp (_floatType, _IntrinsicSymbols._OpNameNegate);
    _FloatAddOp            = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameAdd);
    _FloatSubtractOp       = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameSub);
    _FloatMultiplyOp       = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameMul);
    _FloatDivideOp         = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameDiv);
    _FloatAddAssignOp      = AddAssignOp(_floatType, _IntrinsicSymbols._OpNameAddRMW);
    _FloatSubtractAssignOp = AddAssignOp(_floatType, _IntrinsicSymbols._OpNameSubRMW);
    _FloatMultiplyAssignOp = AddAssignOp(_floatType, _IntrinsicSymbols._OpNameMulRMW);
    _FloatDivideAssignOp   = AddAssignOp(_floatType, _IntrinsicSymbols._OpNameDivRMW);
    _FloatAbs              = AddUnaryOp (_floatType, _IntrinsicSymbols._FuncNameAbs);

    _IntMultiplyFloatOp    = AddAsymmetricBinaryOp(_intType, _floatType, _floatType, _IntrinsicSymbols._OpNameMul);
    _FloatMultiplyIntOp    = AddAsymmetricBinaryOp(_floatType, _intType, _floatType, _IntrinsicSymbols._OpNameMul);
    
    _FloatGreaterOp        = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameGreater, true);
    _FloatGreaterEqualOp   = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameGreaterEqual, true);
    _FloatLessOp           = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameLess, true);
    _FloatLessEqualOp      = AddBinaryOp(_floatType, _IntrinsicSymbols._OpNameLessEqual, true);

    _LogicQueryOp          = AddUnaryOp(&_logicType, _IntrinsicSymbols._OpNameQuery, true);

    //
    // Array generics
    //

    {
        _ArrayAddOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameAdd);
        TSRef<CTypeVariable> ElementType = _ArrayAddOp->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            _typeType,
            _typeType);
        CArrayType& ArrayType = GetOrCreateArrayType(ElementType.Get());
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&ArrayType, &ArrayType}),
            ArrayType,
            ConvergesEffectSet,
            /*bClosed*/ false,
            {ElementType.Get()},
            true);
        _ArrayAddOp->_NegativeType = &FunctionType;
        _ArrayAddOp->_Signature = SSignature(FunctionType, {
            _ArrayAddOp->CreateDataDefinition(LhsName, &ArrayType),
            _ArrayAddOp->CreateDataDefinition(RhsName, &ArrayType)});
        _ArrayAddOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _ArrayAddOp->AddAttributeClass(_intrinsicClass);
    }

    {
        _ArrayAddAssignOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameAddRMW);
        TSRef<CTypeVariable> ElementType = _ArrayAddAssignOp->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            _typeType,
            _typeType);
        CArrayType& ArrayType = GetOrCreateArrayType(ElementType.Get());
        CReferenceType& ArrayReferenceType = GetOrCreateReferenceType(&ArrayType, &ArrayType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&ArrayReferenceType, &ArrayType}),
            ArrayType,
            TransactsPredictsEffectSet,
            /*bClosed*/ false,
            {ElementType.Get()},
            true);
        _ArrayAddAssignOp->_NegativeType = &FunctionType;
        _ArrayAddAssignOp->_Signature = SSignature(FunctionType, {
            _ArrayAddAssignOp->CreateDataDefinition(LhsName, &ArrayReferenceType),
            _ArrayAddAssignOp->CreateDataDefinition(RhsName, &ArrayType)});
        _ArrayAddAssignOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _ArrayAddAssignOp->AddAttributeClass(_intrinsicClass);
    }

    {
        _ArrayLength = CreateIntrinsicFunction(
            _Symbols->AddChecked("operator'array.Length'"),
            /*Params*/ {},
            /*ReturnType*/ *_intType,
            ConvergesEffectSet);
        _ArrayLength->_ExtensionFieldAccessorKind = EExtensionFieldAccessorKind::ExtensionDataMember;
    }

    {
        _ArrayCallOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> ElementType = _ArrayCallOp->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            _typeType,
            _typeType);
        CArrayType& ArrayType = GetOrCreateArrayType(ElementType.Get());
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&ArrayType, _intType}),
            *ElementType,
            ConvergesDecidesEffectSet,
            /*bClosed*/ false,
            {ElementType.Get()},
            true);
        _ArrayCallOp->_NegativeType = &FunctionType;
        _ArrayCallOp->_Signature = SSignature(FunctionType, {
            _ArrayCallOp->CreateDataDefinition(_Symbols->AddChecked("Array"), &ArrayType),
            _ArrayCallOp->CreateDataDefinition(_Symbols->AddChecked("Index"), _intType)});
        _ArrayCallOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _ArrayCallOp->AddAttributeClass(_intrinsicClass);
    }

    {
        // tuple(ref([]t, []u), int) -> ref(t, u)
        _ArrayRefCallOp0 = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> ElementNegativeType = _ArrayRefCallOp0->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            _typeType,
            _typeType);
        TSRef<CTypeVariable> ElementPositiveType = _ArrayRefCallOp0->CreateTypeVariable(
            _Symbols->AddChecked("u"),
            _typeType,
            _typeType);
        CArrayType& ArrayNegativeType = GetOrCreateArrayType(ElementNegativeType.Get());
        CArrayType& ArrayPositiveType = GetOrCreateArrayType(ElementPositiveType.Get());
        CReferenceType& ArrayReferenceType = GetOrCreateReferenceType(&ArrayNegativeType, &ArrayPositiveType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&ArrayReferenceType, _intType}),
            GetOrCreateReferenceType(ElementNegativeType.Get(), ElementPositiveType.Get()),
            ConvergesReadsDecidesPredictsEffectSet,
            /*bClosed*/ false,
            {ElementNegativeType.Get(), ElementPositiveType.Get()},
            true);
        _ArrayRefCallOp0->_NegativeType = &FunctionType;
        _ArrayRefCallOp0->_Signature = SSignature(FunctionType, {
            _ArrayRefCallOp0->CreateDataDefinition(_Symbols->AddChecked("Array"), &ArrayReferenceType),
            _ArrayRefCallOp0->CreateDataDefinition(_Symbols->AddChecked("Index"), _intType)});
        _ArrayRefCallOp0->SetAccessLevel({SAccessLevel::EKind::Public});
        _ArrayRefCallOp0->AddAttributeClass(_intrinsicClass);
    }

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
    {
        // tuple(ref(false, []u), int) -> ref(false, u)
        _ArrayRefCallOp1 = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> ElementPositiveType = _ArrayRefCallOp1->CreateTypeVariable(
            _Symbols->AddChecked("u"),
            _typeType,
            _typeType);
        CArrayType& ArrayPositiveType = GetOrCreateArrayType(ElementPositiveType.Get());
        CReferenceType& ArrayReferenceType = GetOrCreateReferenceType(&_falseType, &ArrayPositiveType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&ArrayReferenceType, _intType}),
            GetOrCreateReferenceType(&_falseType, ElementPositiveType.Get()),
            ConvergesReadsDecidesPredictsEffectSet,
            /*bClosed*/ false,
            {ElementPositiveType.Get()},
            true);
        _ArrayRefCallOp1->_NegativeType = &FunctionType;
        _ArrayRefCallOp1->_Signature = SSignature(FunctionType, {
            _ArrayRefCallOp1->CreateDataDefinition(_Symbols->AddChecked("Array"), &ArrayReferenceType),
            _ArrayRefCallOp1->CreateDataDefinition(_Symbols->AddChecked("Index"), _intType)});
        _ArrayRefCallOp1->SetAccessLevel({SAccessLevel::EKind::Public});
        _ArrayRefCallOp1->AddAttributeClass(_intrinsicClass);
        _ArrayRefCallOp1->_LowerIdenticalFunctions.Emplace(_ArrayRefCallOp0);
    }
#endif

    CTypeType& ComparableSubtypeType = GetOrCreateTypeType(&_falseType, &_comparableType);

    //
    // Map generics
    //
    {
        // tuple(ref([t]u, [t]v), t) -> ref(u, v)
        _MapRefCallOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> KeyType = _MapRefCallOp->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            &ComparableSubtypeType,
            &ComparableSubtypeType);
        TSRef<CTypeVariable> ValueNegativeType = _MapRefCallOp->CreateTypeVariable(
            _Symbols->AddChecked("u"),
            _typeType,
            _typeType);
        TSRef<CTypeVariable> ValuePositiveType = _MapRefCallOp->CreateTypeVariable(
            _Symbols->AddChecked("v"),
            _typeType,
            _typeType);
        CMapType& MapNegativeType = GetOrCreateMapType(KeyType.Get(), ValueNegativeType.Get());
        CMapType& MapPositiveType = GetOrCreateMapType(KeyType.Get(), ValuePositiveType.Get());
        CReferenceType& MapReferenceType = GetOrCreateReferenceType(&MapNegativeType, &MapPositiveType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&MapReferenceType, KeyType.Get()}),
            GetOrCreateReferenceType(ValueNegativeType.Get(), ValuePositiveType.Get()),
            ConvergesReadsDecidesPredictsEffectSet,
            /*bClosed*/ false,
            {KeyType.Get(), ValueNegativeType.Get(), ValuePositiveType.Get()},
            true);
        _MapRefCallOp->_NegativeType = &FunctionType;
        _MapRefCallOp->_Signature = SSignature(FunctionType, {
            _MapRefCallOp->CreateDataDefinition(_Symbols->AddChecked("Map"), &MapReferenceType),
            _MapRefCallOp->CreateDataDefinition(_Symbols->AddChecked("Key"), KeyType.Get())
        });
        _MapRefCallOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _MapRefCallOp->AddAttributeClass(_intrinsicClass);
    }

    {
        _MapLength = CreateIntrinsicFunction(
            _Symbols->AddChecked("operator'map.Length'"),
            /*Params =*/{},
            /*ReturnType =*/*_intType,
            ConvergesEffectSet);
        _MapLength->_ExtensionFieldAccessorKind = EExtensionFieldAccessorKind::ExtensionDataMember;
    }

    {
        _MapConcatenateMaps = VerseModuleBuiltInPart.CreateFunction(_Symbols->AddChecked("ConcatenateMaps"));
        TSRef<CTypeVariable> KeyType = _MapConcatenateMaps->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            &ComparableSubtypeType,
            &ComparableSubtypeType);
        TSRef<CTypeVariable> ValueType = _MapConcatenateMaps->CreateTypeVariable(
            _Symbols->AddChecked("u"),
            _typeType,
            _typeType);
        CMapType& MapType = GetOrCreateMapType(KeyType.Get(), ValueType.Get());
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&MapType, &MapType}),
            MapType,
            ConvergesEffectSet,
            /*bClosed*/ false,
            {KeyType.Get(), ValueType.Get()},
            true);
        _MapConcatenateMaps->_NegativeType = &FunctionType;
        _MapConcatenateMaps->_Signature = SSignature(FunctionType, {
            _MapConcatenateMaps->CreateDataDefinition(LhsName, &MapType),
            _MapConcatenateMaps->CreateDataDefinition(RhsName, &MapType)});
        _MapConcatenateMaps->SetAccessLevel({SAccessLevel::EKind::Public});
        _MapConcatenateMaps->AddAttributeClass(_intrinsicClass);
    }

    //
    // Weak map generics
    //
    {
        // TODO
        // Ideally
        // tuple([comparable]u, comparable) -> u
        // except the intrinsic doesn't unbox the comparable key, and the
        // actual type of
        // tuple(t[u], t) -> u
        // often avoids boxing.  This doesn't matter for the new VM.
        _WeakMapCallOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> KeyType = _WeakMapCallOp->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            &ComparableSubtypeType,
            &ComparableSubtypeType);
        TSRef<CTypeVariable> ValueType = _WeakMapCallOp->CreateTypeVariable(
            _Symbols->AddChecked("u"),
            _typeType,
            _typeType);
        CMapType& MapType = GetOrCreateWeakMapType(*KeyType, *ValueType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&MapType, KeyType.Get()}),
            *ValueType,
            ConvergesDecidesEffectSet,
            /*bClosed*/ false,
            {KeyType.Get(), ValueType.Get()},
            true);
        _WeakMapCallOp->_NegativeType = &FunctionType;
        _WeakMapCallOp->_Signature = SSignature(FunctionType, {
            _WeakMapCallOp->CreateDataDefinition(_Symbols->AddChecked("Map"), &MapType),
            _WeakMapCallOp->CreateDataDefinition(_Symbols->AddChecked("Key"), KeyType.Get())});
        _WeakMapCallOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _WeakMapCallOp->AddAttributeClass(_intrinsicClass);
    }

    {
        // tuple(ref(weak_map(t, u), weak_map(t, v)), t) -> ref(u, v)
        _WeakMapRefCallOp0 = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> KeyType = _WeakMapRefCallOp0->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            &ComparableSubtypeType,
            &ComparableSubtypeType);
        TSRef<CTypeVariable> ValueNegativeType = _WeakMapRefCallOp0->CreateTypeVariable(
            _Symbols->AddChecked("u"),
            _typeType,
            _typeType);
        TSRef<CTypeVariable> ValuePositiveType = _WeakMapRefCallOp0->CreateTypeVariable(
            _Symbols->AddChecked("v"),
            _typeType,
            _typeType);
        CMapType& WeakMapNegativeType = GetOrCreateWeakMapType(*KeyType, *ValueNegativeType);
        CMapType& WeakMapPositiveType = GetOrCreateWeakMapType(*KeyType, *ValuePositiveType);
        CReferenceType& WeakMapReferenceType = GetOrCreateReferenceType(&WeakMapNegativeType, &WeakMapPositiveType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&WeakMapReferenceType, KeyType.Get()}),
            GetOrCreateReferenceType(ValueNegativeType.Get(), ValuePositiveType.Get()),
            ConvergesReadsDecidesPredictsEffectSet,
            /*bClosed*/ false,
            {KeyType.Get(), ValueNegativeType.Get(), ValuePositiveType.Get()},
            true);
        _WeakMapRefCallOp0->_NegativeType = &FunctionType;
        _WeakMapRefCallOp0->_Signature = SSignature(FunctionType, {
            _WeakMapRefCallOp0->CreateDataDefinition(_Symbols->AddChecked("Map"), &WeakMapReferenceType),
            _WeakMapRefCallOp0->CreateDataDefinition(_Symbols->AddChecked("Key"), KeyType.Get())
        });
        _WeakMapRefCallOp0->SetAccessLevel({ SAccessLevel::EKind::Public });
        _WeakMapRefCallOp0->AddAttributeClass(_intrinsicClass);
    }

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
    {
        // tuple(ref(false, weak_map(comparable, v)), comparable) -> ref(false, v)
        _WeakMapRefCallOp1 = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameCall);
        TSRef<CTypeVariable> ValuePositiveType = _WeakMapRefCallOp1->CreateTypeVariable(
            _Symbols->AddChecked("v"),
            _typeType,
            _typeType);
        CMapType& WeakMapPositiveType = GetOrCreateWeakMapType(_comparableType, *ValuePositiveType);
        CReferenceType& WeakMapReferenceType = GetOrCreateReferenceType(&_falseType, &WeakMapPositiveType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&WeakMapReferenceType, &_comparableType}),
            GetOrCreateReferenceType(&_falseType, ValuePositiveType.Get()),
            ConvergesReadsDecidesPredictsEffectSet,
            /*bClosed*/ false,
            {ValuePositiveType.Get()},
            true);
        _WeakMapRefCallOp1->_NegativeType = &FunctionType;
        _WeakMapRefCallOp1->_Signature = SSignature(FunctionType, {
            _WeakMapRefCallOp1->CreateDataDefinition(_Symbols->AddChecked("Map"), &WeakMapReferenceType),
            _WeakMapRefCallOp1->CreateDataDefinition(_Symbols->AddChecked("Key"), &_comparableType)
        });
        _WeakMapRefCallOp1->SetAccessLevel({ SAccessLevel::EKind::Public });
        _WeakMapRefCallOp1->AddAttributeClass(_intrinsicClass);
        _WeakMapRefCallOp1->_LowerIdenticalFunctions.Emplace(_MapRefCallOp);
        _WeakMapRefCallOp1->_LowerIdenticalFunctions.Emplace(_WeakMapRefCallOp0);
    }
#endif

    {
        // @code
        // weak_map(t:subtype(comparable), u:type) := intrinsic{}
        // @endcode
        _WeakMapOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._FuncNameWeakMap);

        auto [ExplicitKeyType, KeyType, NegativeKeyType] = CreateExplicitTypeParam(
            _WeakMapOp,
            _Symbols->AddChecked("KeyType"),
            _Symbols->AddChecked("t"),
            _Symbols->AddChecked("u"),
            &ComparableSubtypeType);

        auto [ExplicitValueType, ValueType, NegativeValueType] = CreateExplicitTypeParam(
            _WeakMapOp,
            _Symbols->AddChecked("ValueType"),
            _Symbols->AddChecked("v"),
            _Symbols->AddChecked("w"),
            _typeType);

        CMapType& MapType = GetOrCreateWeakMapType(*KeyType, *ValueType);

        CMapType& NegativeMapType = MapType;

        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({ExplicitKeyType->GetType(), ExplicitValueType->GetType()}),
            GetOrCreateTypeType(&MapType, &NegativeMapType),
            ConvergesEffectSet,
            /*bClosed*/ false,
            {KeyType, NegativeKeyType, ValueType, NegativeValueType},
            true);

        _WeakMapOp->_NegativeType = &FunctionType;
        _WeakMapOp->_Signature = SSignature(FunctionType, {
            ExplicitKeyType,
            ExplicitValueType});
        _WeakMapOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _WeakMapOp->AddAttributeClass(_intrinsicClass);
    }

    //
    // Option generics
    //

    {
        _OptionQueryOp = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._OpNameQuery);
        TSRef<CTypeVariable> ValueType = _OptionQueryOp->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            _typeType,
            _typeType);
        COptionType& OptionType = GetOrCreateOptionType(ValueType.Get());
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            OptionType,
            *ValueType,
            ConvergesDecidesEffectSet,
            /*bClosed*/ false,
            {ValueType.Get()},
            true);
        _OptionQueryOp->_NegativeType = &FunctionType;
        _OptionQueryOp->_Signature = SSignature(
            FunctionType,
            {_OptionQueryOp->CreateDataDefinition(ValName, &OptionType)});
        _OptionQueryOp->SetAccessLevel({SAccessLevel::EKind::Public});
        _OptionQueryOp->AddAttributeClass(_intrinsicClass);
    }

    //
    // `FitsInPlayer`
    //
    {
        const CTypeType& PersistableSubtypeType = GetOrCreateTypeType(&_falseType, &_persistableType);
        _FitsInPlayerMap = VerseModuleBuiltInPart.CreateFunction(_IntrinsicSymbols._FuncNameFitsInPlayerMap);
        TSRef<CTypeVariable> ValType = _FitsInPlayerMap->CreateTypeVariable(
            _Symbols->AddChecked("t"),
            &PersistableSubtypeType,
            &PersistableSubtypeType);
        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            *ValType,
            *ValType,
            ConvergesReadsDecidesEffectSet,
            /*bClosed*/ false,
            {ValType.Get()},
            true);
        _FitsInPlayerMap->_NegativeType = &FunctionType;
        _FitsInPlayerMap->_Signature = SSignature(
            FunctionType,
            {_FitsInPlayerMap->CreateDataDefinition(ValName, ValType.Get())});
        _FitsInPlayerMap->SetAccessLevel({SAccessLevel::EKind::Public});
        _FitsInPlayerMap->AddAttributeClass(_intrinsicClass);
    }

    //
    // getter/setter (for use in attributes)
    //
    {
        _Getter = CreateFunction(
          _Symbols->AddChecked("getter"), {{_Symbols->AddChecked("_"), &_anyType}}, *_getterClass, ComputesEffectSet
        );
        _Getter->SetAccessLevel({SAccessLevel::EKind::EpicInternal});

        _Setter = CreateFunction(
          _Symbols->AddChecked("setter"), {{_Symbols->AddChecked("_"), &_anyType}}, *_setterClass, ComputesEffectSet
        );
        _Setter->SetAccessLevel({SAccessLevel::EKind::EpicInternal});
    }

{
        // UnsafeCast(X:any, t:type):t = intrinsic{}
        _UnsafeCast = VerseModuleBuiltInPart.CreateFunction(_Symbols->AddChecked("UnsafeCast"));
        auto [ExplicitType, ResultType, NegativeResultType] = CreateExplicitTypeParam(
            _UnsafeCast,
            _Symbols->AddChecked("T"),
            _Symbols->AddChecked("t"),
            _Symbols->AddChecked("u"),
            _typeType
        );

        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&_anyType, ExplicitType->GetType()}),
            *ResultType,
            ConvergesEffectSet,
            /*bClosed*/ false,
            {ResultType, NegativeResultType},
            false
        );
        _UnsafeCast->_NegativeType = &FunctionType;
        _UnsafeCast->_Signature = SSignature(
            FunctionType,
            {_UnsafeCast->CreateDataDefinition(_Symbols->AddChecked("Value"), &_anyType),
             ExplicitType}
        );
        _UnsafeCast->SetAccessLevel({SAccessLevel::EKind::EpicInternal});
        _UnsafeCast->AddAttributeClass(_intrinsicClass);
    }


    {
        // PredictsGetDataValue(:any, :string):t = intrinsic{}
        _PredictsGetDataValue = VerseModuleBuiltInPart.CreateFunction(_Symbols->AddChecked("PredictsGetDataValue"));

        // nb: this function is implicitly specialized during semantic
        // analysis (to obtain `t`)

        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&_anyType, _stringAlias->GetType()}),
            _anyType,
            ConvergesEffectSet,
            /*bClosed*/ false,
            {},
            false
        );

        _PredictsGetDataValue->_NegativeType = &FunctionType;
        _PredictsGetDataValue->_Signature = SSignature(
            FunctionType,
            {_PredictsGetDataValue->CreateDataDefinition(_Symbols->AddChecked("Object"), &_anyType),
             _PredictsGetDataValue->CreateDataDefinition(_Symbols->AddChecked("FieldName"), _stringAlias->GetType())}
        );

        _PredictsGetDataValue->SetAccessLevel({SAccessLevel::EKind::EpicInternal});
        _PredictsGetDataValue->AddAttributeClass(_intrinsicClass);
    }

    {
        // PredictsGetDataRef(:any, :string):ref t = intrinsic{}

        // nb: this function is implicitly specialized during semantic
        // analysis (to obtain `t`)
        _PredictsGetDataRef = VerseModuleBuiltInPart.CreateFunction(_Symbols->AddChecked("PredictsGetDataRef"));

        const CFunctionType& FunctionType = GetOrCreateFunctionType(
            GetOrCreateTupleType({&_anyType, _stringAlias->GetType()}),
            _anyType,
            ConvergesEffectSet,
            /*bClosed*/ false,
            {},
            false
        );

        _PredictsGetDataRef->_NegativeType = &FunctionType;
        _PredictsGetDataRef->_Signature = SSignature(
            FunctionType,
            {_PredictsGetDataRef->CreateDataDefinition(_Symbols->AddChecked("Object"), &_anyType),
             _PredictsGetDataRef->CreateDataDefinition(_Symbols->AddChecked("FieldName"), _stringAlias->GetType())}
        );

        _PredictsGetDataRef->SetAccessLevel({SAccessLevel::EKind::EpicInternal});
        _PredictsGetDataRef->AddAttributeClass(_intrinsicClass);
    }

    //
    // Intrinsic data definitions
    // 

    //
    // Floats
    //

    {
        const CFloatType& InfType = GetOrCreateConstrainedFloatType(std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity());
        _InfDefinition = VerseModuleBuiltInPart.CreateDataDefinition(_IntrinsicSymbols._Inf, &InfType);
        _InfDefinition->_NegativeType = &InfType;
        _InfDefinition->SetAccessLevel({SAccessLevel::EKind::Public});
        _InfDefinition->AddAttributeClass(_intrinsicClass);
    }

    {
        const CFloatType& NaNType = GetOrCreateConstrainedFloatType(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN());
        _NaNDefinition = VerseModuleBuiltInPart.CreateDataDefinition(_IntrinsicSymbols._NaN, &NaNType);
        _NaNDefinition->_NegativeType = &NaNType;
        _NaNDefinition->SetAccessLevel({SAccessLevel::EKind::Public});
        _NaNDefinition->AddAttributeClass(_intrinsicClass);
    }
}

void CSemanticProgram::PopulateEffectDescriptorTable()
{
    ULANG_ASSERTF(!bEffectsTablePopulated, "Reinitializing the effects table is not allowed!");
    bEffectsTablePopulated = true;

    //                            Effect Key              EffectSet to apply              Effect bits to rescind before applying effect                                                                Effect classes that can't coexist or are considered redundant with the key class                               Allow in decomposition
    _EffectDescriptorTable.Insert(_readsClass,            { EffectSets::Reads,            EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,                            { _transactsClass } });
    _EffectDescriptorTable.Insert(_writesClass,           { EffectSets::Writes,           EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,                            { _transactsClass } });
    _EffectDescriptorTable.Insert(_allocatesClass,        { EffectSets::Allocates,        EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,                            { _transactsClass, _variesClassDeprecated } });
    _EffectDescriptorTable.Insert(_transactsClass,        { EffectSets::Transacts,        EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,                            { _readsClass, _writesClass, _allocatesClass, _variesClassDeprecated, _computesClass, _convergesClass } });
    _EffectDescriptorTable.Insert(_computesClass,         { EffectSets::Computes,         EEffect::diverges | EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,        { _transactsClass, _variesClassDeprecated, _convergesClass } });
    _EffectDescriptorTable.Insert(_convergesClass,        { EffectSets::Converges,        EEffect::diverges | EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,        { _transactsClass, _variesClassDeprecated, _computesClass  } });
    _EffectDescriptorTable.Insert(_suspendsClass,         { EffectSets::Suspends,         EEffect::suspends,                                                                                       {} });
    _EffectDescriptorTable.Insert(_decidesClass,          { EffectSets::Decides,          EEffect::decides,                                                                                        {} });
    _EffectDescriptorTable.Insert(_predictsClass,         { {},                           EEffect::dictates,                                                                                       {} });

    _EffectDescriptorTable.Insert(_variesClassDeprecated, { EffectSets::VariesDeprecated, EEffect::reads | EEffect::writes | EEffect::allocates | EEffect::no_rollback,                                               { _transactsClass, _allocatesClass, _computesClass, _convergesClass },                                         false });

    // Create any legacy effects tables that might come up
    {
        // Duplicate the latest table and augment the meaning of decides to imply diverges as this aligns with the legacy effects (pre-CL33775275)
        for (const TKeyValuePair<const CClass*, SEffectDescriptor>& DescPair : _EffectDescriptorTable)
        {
            _EffectDescriptorTable_Pre3100.Insert(DescPair._Key, DescPair._Value);
        }

        _EffectDescriptorTable_Pre3100[_decidesClass]._EffectSet |= EffectSets::Computes;
    }

    for (const TKeyValuePair<const CClass*, SEffectDescriptor>& DescPair : _EffectDescriptorTable)
    {
        _AllEffectClasses.Add(DescPair._Key);
    }

    for (const TKeyValuePair<const CClass*, SEffectDescriptor>& DescPair : _EffectDescriptorTable)
    {
        if (DescPair._Value._AllowInDecomposition)
        {
            _OrderedEffectDecompositionData.Add({ DescPair._Value._EffectSet, DescPair._Key });
        }
    }

    {
        // (Stable!-)Sort the decomp table to give us the heaviest effect classes (eg. transacts) first.
        //  This will naturally favor the aggregate effect classes over many singles - ie. <transacts> instead of something like <reads><writes><allocates><computes>
        _OrderedEffectDecompositionData.StableSort([](const SDecompositionMapping& A, const SDecompositionMapping& B)
        {
            if (A.Effects.Num() == B.Effects.Num())
            {
                // alphabetical sorting is important because this code is indirectly used in mangled symbol generation
                return A.Class->AsNameStringView() < B.Class->AsNameStringView();
            }
            
            return A.Effects.Num() > B.Effects.Num();
        });

        for (int32_t I = 0; I < _OrderedEffectDecompositionData.Num(); ++I)
        {
            const SDecompositionMapping& Mapping = _OrderedEffectDecompositionData[I];
            _OrderedEffectDecompositionDataIndexFromClass.Insert(Mapping.Class, I);
        }
    }

    ValidateEffectDescriptorTable(_EffectDescriptorTable);
    ValidateEffectDescriptorTable(_EffectDescriptorTable_Pre3100);
}

void CSemanticProgram::ValidateEffectDescriptorTable(const TMap<const CClass*, SEffectDescriptor>& DescriptorTable) const
{
    ULANG_ASSERTF(bEffectsTablePopulated, "Effects descriptor table not populated!");

    for (const auto& DescPair : DescriptorTable)
    {
        const CClass* SourceClass = DescPair._Key;
        const SEffectDescriptor& SourceDescriptor = DescPair._Value;
        ULANG_ASSERTF(SourceClass != nullptr, "Null keys are not allowed inside the effect descriptor table");

        for (const CClass* TargetClass : SourceDescriptor._MutualExclusions)
        {
            ULANG_ASSERTF(TargetClass != nullptr, "Null references are not allowed inside the effect descriptor table - mutual exclusion list for `%s`", SourceClass->AsNameCString());
            ULANG_ASSERTF(SourceClass != TargetClass, "Effect classes cannot be mutually exclusive with themselves - `%s`", SourceClass->AsNameCString());

            const SEffectDescriptor* TargetDescriptor = DescriptorTable.Find(TargetClass);
            ULANG_ASSERTF(TargetDescriptor != nullptr, "All mutually exclusive effect classes must also have a descriptor in the table - `%s` is missing", TargetClass->AsNameCString());
            ULANG_ASSERTF(TargetDescriptor->_MutualExclusions.Contains(SourceClass), "All mutual exclusion relationships must be reciprocated - `%s` lacks `%s`", TargetClass->AsNameCString(), SourceClass->AsNameCString());
        }

        ULANG_ASSERTF(_AllEffectClasses.Contains(SourceClass), "All effect classes must be in both the descriptor table and the all-effects list", SourceClass->AsNameCString());
    }

    for (const CClass* EffectClass : _AllEffectClasses)
    {
        ULANG_ASSERTF(DescriptorTable.Contains(EffectClass), "All effect classes must be in both the descriptor table and the all-effects list", EffectClass->AsNameCString());
    }
}

const TMap<const CClass*, SEffectDescriptor>& CSemanticProgram::GetEffectDescriptorTableForVersion(uint32_t UploadedAtFNVersion) const
{
    if (!VerseFN::UploadedAtFNVersion::DecidesEffectNoLongerImpliesComputes(UploadedAtFNVersion))
    {
        return _EffectDescriptorTable_Pre3100;
    }

    return _EffectDescriptorTable;
}

const SEffectDescriptor& CSemanticProgram::FindEffectDescriptorChecked(const CClass* effectClass, uint32_t UploadedAtFNVersion /*= Latest*/ ) const
{
    const SEffectDescriptor* ResultDescriptor = GetEffectDescriptorTableForVersion(UploadedAtFNVersion).Find(effectClass);

    ULANG_ASSERTF(ResultDescriptor != nullptr, "Failed to find an effect descriptor for the `%s` effect class", effectClass->AsNameCString());
    
    return *ResultDescriptor;
}

TOptional<SEffectSet> CSemanticProgram::ConvertEffectClassesToEffectSet(
    const TArray<const CClass*>& EffectClasses,
    const SEffectSet& DefaultEffectSet,
    SConvertEffectClassesToEffectSetError* OutError /*= nullptr*/,
    uint32_t UploadedAtFNVersion /*=Latest*/) const
{
    ULANG_ASSERTF(bEffectsTablePopulated, "Effects descriptor table not populated!");

    bool bFoundError{};

    // Check that all these effect classes can coexist
    for (int I = 0; I < EffectClasses.Num(); ++I)
    {
        const uLang::SEffectDescriptor& OuterDesc = FindEffectDescriptorChecked(EffectClasses[I], UploadedAtFNVersion);
        for (int J = I + 1; J < EffectClasses.Num(); ++J)
        {
            if (OuterDesc._MutualExclusions.Contains(EffectClasses[J]))
            {
                if (OutError)
                {
                    OutError->InvalidPairs.Add({EffectClasses[I], EffectClasses[J]});
                }
                if (!bFoundError)
                {
                    bFoundError = true;
                }
            }
        }
    }

    SEffectSet Result = DefaultEffectSet;
    SEffectSet AddedEffects = SEffectSet{};

    const TMap<const CClass*, SEffectDescriptor>& EffectDescriptorTable = GetEffectDescriptorTableForVersion(UploadedAtFNVersion);

    for (const CClass* EffectClass : EffectClasses)
    {
        if (const uLang::SEffectDescriptor* EffectDesc = EffectDescriptorTable.Find(EffectClass))
        {
            Result &= ~EffectDesc->_RescindFromDefault;
            AddedEffects |= EffectDesc->_EffectSet;
        }
    }

    if (EffectClasses.Contains(_predictsClass))
    {
        Result &= ~EffectSets::Dictates;
        AddedEffects &= ~EffectSets::Dictates;
    }

    Result |= AddedEffects;

    if (bFoundError)
    {
        if (OutError)
        {
            OutError->ResultSet = Result;
        }
        return {};
    }

    return Result;
}

// Convert an effect set into a set of code-side effect classes
TOptional<TArray<const CClass*>> CSemanticProgram::ConvertEffectSetToEffectClasses(
    const SEffectSet& TargetSet,
    const SEffectSet& DefaultEffectSet) const
{
    ULANG_ASSERTF(
        bEffectsTablePopulated,
        "Effects descriptor table must be populated before calling this function.");

    if (TArray<const CClass*>* Cached = _CachedEffectSetToEffectClasses.Find({TargetSet, DefaultEffectSet}))
    {
        return {*Cached};
    }

    auto&& ProducesTargetSet = [&](const TArray<const CClass*>& Candidate)
    {
        // It is currently not necessary to support the Effect-set to Classes conversion with
        // versioned effect tables.  That's only used for digest creation and some
        // current-version-only cases like the LSP.
        const TOptional<SEffectSet> CandidateSet =
            ConvertEffectClassesToEffectSet(Candidate, DefaultEffectSet, nullptr, VerseFN::UploadedAtFNVersion::Latest);
        return CandidateSet && *CandidateSet == TargetSet;
    };

    TOptional<TArray<const CClass*>> Result;
    TArray<const CClass*> Candidates;

    TFunction<void(int32_t)> Search = [&](int32_t I)
    {
        if (I == _OrderedEffectDecompositionData.Num())
        {
            if (ProducesTargetSet(Candidates) && (!Result || Candidates.Num() < Result->Num()))
            {
                Result = {Candidates};
            }
            return;
        }

        const CClass* Class = _OrderedEffectDecompositionData[I].Class;
        // try without Class:
        Search(I + 1);

        // try with Class:
        Candidates.Push(Class);
        Search(I + 1);
        Candidates.Pop();
    };

    Search(0);

    if (Result)
    {
        // the above algorithm isn't stable, so we have to sort the result according to the effect
        // classes' order of appearance in _OrderedEffectDecompositionData:
        auto&& OrderedIndexOf = [&](const CClass& Class) -> int32_t
        {
            const int32_t* I = _OrderedEffectDecompositionDataIndexFromClass.Find(&Class);
            ULANG_ASSERT(I);
            return *I;
        };
        Result->StableSort([&](const CClass& A, const CClass& B)
        {
            return OrderedIndexOf(A) < OrderedIndexOf(B);
        });

        _CachedEffectSetToEffectClasses.Insert({TargetSet, DefaultEffectSet}, *Result);
    }

    return Result;
}

const SSymbolDefinitionArray* CSemanticProgram::GetGlobalDefinitionsBySymbol(CSymbol Symbol) const
{
    return _GlobalSymbolMap.Find(Symbol);
}

CDefinition* CSemanticProgram::FindDefinitionByVersePathInternal(CUTF8StringView VersePath) const
{
    const CLogicalScope* Scope = this;
    CDefinition* Result = nullptr;
    bool bError = false;
    FilePathUtils::ForeachPartOfPath(VersePath, [this, &VersePath, &Scope, &Result, &bError](const uLang::CUTF8StringView& Part)
        {
            if (Part.IsFilled() && !bError)
            {
                TOptional<CSymbol> PartSymbol = _Symbols->Find(Part);
                if (!PartSymbol)
                {
                    bError = true;
                }
                else
                {
                    for (CDefinition* Definition : Scope->GetDefinitions())
                    {
                        if (Definition->GetName() == PartSymbol)
                        {
                            // Is this the leaf of the VersePath?
                            if (Part._End == VersePath._End)
                            {
                                // Yes, then that's the definition we want
                                Result = Definition;
                            }
                            else if (CModule* Module = Definition->AsNullable<CModule>())
                            {
                                // Otherwise it better be a module
                                Scope = Module;
                            }
                            else
                            {
                                bError = true;
                            }
                            break;
                        }
                    }
                }
            }
        });

    return Result;
}

#if WITH_VERSE_BPVM

// A tracking structure for profile-time data defined as a mirror of FProfileLocus
const CTupleType* CSemanticProgram::GetProfileLocusType()
{
    if (!_ProfileLocusType)
    {
        _ProfileLocusType = &GetOrCreateTupleType(
            {
                _intType,               // BeginRow
                _intType,               // BeginColumn
                _intType,               // EndRow
                _intType,               // EndColumn
                _stringAlias->GetType() // SnippetName
            });
    }

    return _ProfileLocusType;
}

// A tracking structure for profile-time data defined as a mirror of FSolarisProfilingData
const CTupleType* CSemanticProgram::GetProfileDataType()
{
    if (!_ProfileDataType)
    {
        if (const CTypeBase* ProfileLocusType = GetProfileLocusType())
        {
            _ProfileDataType = &GetOrCreateTupleType(
                {
                    _intType,           // WallTimeStart
                    ProfileLocusType,   // Locus
                });
        }
    }
    return _ProfileDataType;
}
#endif // WITH_VERSE_BPVM

} // namespace uLang
