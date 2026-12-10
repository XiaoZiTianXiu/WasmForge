// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#pragma once

#include "Templates/Tuple.h"
#include "Templates/Function.h"
#include "uLang/Common/Algo/Cases.h"
#include "uLang/Common/Containers/Array.h"
#include "uLang/Common/Containers/RangeView.h"
#include "uLang/Common/Containers/Set.h"
#include "uLang/Common/Containers/UniquePointerArray.h"
#include "uLang/Common/Misc/EnumUtils.h"
#include "uLang/Common/Text/Named.h"
#include "uLang/Common/Text/UTF8StringBuilder.h"
#include "uLang/Semantics/ClassKind.h"
#include "uLang/Semantics/Effects.h"
#include "uLang/Semantics/IntOrInfinity.h"
#include "uLang/Semantics/MemberOrigin.h"
#include "uLang/Semantics/Revision.h"
#include "uLang/Semantics/SmallDefinitionArray.h"
#include "uLang/Semantics/VisitSet.h"
#include <cmath> // isnan
#include <limits>

#define UE_API VERSECOMPILER_API

namespace uLang
{

// Forward Declaration
struct SQualifier;
class CSymbol;
class CClass;
class CDefinition;
class CFunctionType;
class CAstPackage;
class CExpressionBase;
class CFlowType;
class CFunction;
class CNamedType;
class CNormalType;
class CNominalType;
class CScope;
class CSemanticProgram;
class CTypeVariable;
class CTupleType;
class CUnknownType;
class CAliasType;
class CDataDefinition;
class CCastableType;
class CConcreteType;

// NOTE: (YiLiangSiew) Currently, Visual Verse relies on the numerical values of these enumerations. If you
// change this, be sure to update `BaseVisualVerseSettings.ini` as well.
// Ensure to update uLangToolchainDependencies.natvis if the numerical values of these enumerations are changed.
#define VERSE_ENUM_SEMANTIC_TYPE_KINDS(v) \
    v(Unknown, CUnknownType)\
    v(False, CFalseType)                   /* false, the type containing no possible values */ \
    v(True, CTrueType)                     /* true, the type containing one possible value: false */ \
    v(Void, CVoidType)                     /* void, a functor that maps any value to false */ \
    v(Any, CAnyType)                       /* any, the top type that contains all possible values */ \
    v(Comparable, CComparableType)         /* comparable, top type of all comparable types */ \
    v(Logic, CLogicType)                   /* logic */ \
    v(Int, CIntType)                       /* int */ \
    v(Rational, CRationalType)             /* rational */ \
    v(Float, CFloatType)                   /* float */ \
    v(Char8, CChar8Type)                   /* char/char8 */ \
    v(Char32, CChar32Type)                 /* char32 */ \
    v(Path, CPathType)                     /* path */ \
    v(Range, CRangeType)                   /* an internal type of ranges */ \
    v(Type, CTypeType)                     /* type, the type of types */ \
    v(Class, CClass) \
    v(Module, CModule) \
    v(Enumeration, CEnumeration) \
    v(Array, CArrayType) \
    v(Generator, CGeneratorType) \
    v(Map, CMapType) \
    v(Pointer, CPointerType) \
    v(Reference, CReferenceType) \
    v(Option, COptionType) \
    v(Tuple, CTupleType) \
    v(Function, CFunctionType) \
    v(Variable, CTypeVariable) \
    v(Named, CNamedType) \
    v(Persistable, CPersistableType) \
    v(Castable, CCastableType) \
    v(Concrete, CConcreteType)


enum class ETypeKind : uint8_t
{
#define VISIT_KIND(Name, CppType) Name,
    VERSE_ENUM_SEMANTIC_TYPE_KINDS(VISIT_KIND)
#undef VISIT_KIND
};
VERSECOMPILER_API const char* TypeKindAsCString(ETypeKind Type);

enum class ETypeSyntaxPrecedence : uint8_t
{
    Min = 0,
    List = 0,       // a,b or a;b
    Definition = 1, // a:=b or a:b
    Comparison = 2, // a<=b
    To = 3,         // a->b
    Call = 4,       // a()
};

// Characterizes whether a type is comparable and hashable, just comparable, or incomparable.
// The comparable and hashable vs just comparable distinction is necessary as a temporary limitation of the FProperty-based implementation,
// which doesn't implement hashing for all the types it implements comparison for.
enum class EComparability : uint8_t
{
    Incomparable,
    Comparable,
    ComparableAndHashable
};

// See EFunctionStringFlag.
enum class ETypeStringFlag : uint8_t
{
    Simple,
    Qualified
};

enum class ETypeConstraintFlags : uint8_t
{
    None = 0,
    Castable = 1 << 0,
    Concrete = 1 << 1,
};
ULANG_ENUM_BIT_FLAGS(ETypeConstraintFlags, inline);

VERSECOMPILER_API const char* GetConstraintTypeAsCString(ETypeConstraintFlags TypeConstraints, bool bIsSubtype);

/// Base class for all types
class CTypeBase
{
public:
    CTypeBase(CSemanticProgram& Program): _Program(Program) {}
    virtual ~CTypeBase() = default;

    CSemanticProgram& GetProgram() const { return _Program; }

    /** Normalizes generic types to head-normal types. */
    virtual const CNormalType& GetNormalType() const = 0;

    virtual CNamedType* AsNamedType() { return nullptr; }

    virtual const CNamedType* AsNamedType() const { return nullptr; }

    virtual CFlowType* AsFlowType() { return nullptr; }

    virtual const CFlowType* AsFlowType() const { return nullptr; }

    virtual const CAliasType* AsAliasType() const { return nullptr; }

    virtual bool CanBeCustomAccessorDataType() const = 0;

    virtual bool CanBePredictsVarDataType() const { return false; }

    /**
     * Converts this class into its source code string equivalent, for use in error messages.
     * This is essentially a disassembly of the internal language data-structures into source code.
     * @Notes: The code generated may not round-trip to an equivalent CTypeBase.
     **/
    CUTF8String AsCode(ETypeSyntaxPrecedence OuterPrecedence = ETypeSyntaxPrecedence::Min, ETypeStringFlag Flag = ETypeStringFlag::Simple) const
    {
        TArray<const CFlowType*> VisitedFlowTypes;
        return AsCodeRecursive(OuterPrecedence, VisitedFlowTypes, false, Flag);
    }

    virtual CUTF8String AsCodeRecursive(
        ETypeSyntaxPrecedence OuterPrecedence,
        TArray<const CFlowType*>& VisitedFlowTypes,
        bool bLinkable,
        ETypeStringFlag Flag) const = 0;

    /**
    * As above, but if it's a tuple then doesn't write the enclosing parenthesis, and : before the type.
    **/
    CUTF8String AsParamsCode(ETypeSyntaxPrecedence OuterPrecedence = ETypeSyntaxPrecedence::Min, ETypeStringFlag Flag = ETypeStringFlag::Simple) const
    {
        TArray<const CFlowType*> VisitedFlowTypes;
        return AsParamsCode(OuterPrecedence, VisitedFlowTypes, true, Flag);
    }

    virtual CUTF8String AsParamsCode(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool WithColon, ETypeStringFlag Flag = ETypeStringFlag::Simple) const
    {
        CUTF8StringBuilder DestCode;
        if (WithColon)
        {
            DestCode.Append(":");
        }
        DestCode.Append(AsCodeRecursive(OuterPrecedence, VisitedFlowTypes, false, Flag));
        return DestCode.MoveToString();
    }

    /**
     * As above, but sacrifices readability to ensure that it will not collide with other CTypes.
     */
    CUTF8String AsLinkableCode() const
    {
        TArray<const CFlowType*> VisitedFlowTypes;
        return AsCodeRecursive(ETypeSyntaxPrecedence::Min, VisitedFlowTypes, true, ETypeStringFlag::Simple);
    }

private:
    friend class CSemanticProgram;
    CSemanticProgram& _Program;

    // We introduce a custom type that just contains a unique pointer to tuple types,
    // but compares on the pointee rather than the pointer. While we could use `TURefSet`,
    // that requires us to deeply copy the contents of `CTupleType` to provide a `Key`,
    // which includes a `TArray`. Yuck! Much faster to just introduce a new type.
    struct CUniqueTupleTypeWithPointeeEquality;

    mutable TSet<CUniqueTupleTypeWithPointeeEquality> _TupleTypesStartingWithThisType;

    // We introduce a custom type that just contains a unique pointer to function types,
    // but compares on the pointee rather than the pointer. While we could use `TURefSet`,
    // that requires us to deeply copy the contents of `CFunctionType` to provide a `Key`,
    // which includes a `TArray`. Yuck! Much faster to just introduce a new type.
    struct CUniqueFunctionTypeWithPointeeEquality;

    mutable TSet<CUniqueFunctionTypeWithPointeeEquality> _FunctionTypesWithThisParameterType;
};

/// A normal type: a head normal form of types where the head is not a parametric type instantiation.
class CNormalType : public CTypeBase
{
public:
    CNormalType(ETypeKind Kind, CSemanticProgram& Program): CTypeBase(Program), _Kind(Kind) {}

    ETypeKind GetKind() const { return _Kind; }

    template<typename TType>
    TType& AsChecked() { ULANG_ASSERTF(IsA<TType>(), "Failed to cast Type."); return *static_cast<TType*>(this); }

    template<typename TType>
    TType const& AsChecked() const { ULANG_ASSERTF(IsA<TType>(), "Failed to cast Type."); return *static_cast<const TType*>(this); }

    template<typename TType>
    bool IsA() const { return _Kind == TType::StaticTypeKind; }

    template<typename TType>
    TType* AsNullable() { return IsA<TType>() ? static_cast<TType*>(this) : nullptr; }

    template<typename TType>
    TType const* AsNullable() const { return IsA<TType>() ? static_cast<TType const*>(this) : nullptr; }

    /**
     * If this type is a CReferenceType, this gets the non-reference
     * value type, otherwise returns itself
     **/
    virtual const CTypeBase* GetReferenceValueType() const { return this; }
    
    /**
     * Gets the innermost type of this type
     **/
    virtual const CTypeBase* GetInnerType() const { return this; }

    /** @return `this` as a `CNominalType`, or `nullptr` if `this` is not a `CNominalType` **/
    virtual const CNominalType* AsNominalType() const { return nullptr; }

    /** Returns whether this type is comparable for equality */
    virtual EComparability GetComparability() const { return EComparability::Incomparable; }

    /** Returns whether this type is `persistable` */
    virtual bool IsPersistable() const = 0;

    virtual bool IsExplicitlyCastable() const = 0;
    
    virtual bool IsExplicitlyConcrete() const = 0;

    /**
     * Look up a member in this type.
     */
    UE_API SmallDefinitionArray FindInstanceMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage = nullptr) const;
    virtual SmallDefinitionArray FindInstanceMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const { return {}; }
    UE_API SmallDefinitionArray FindTypeMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier) const;
    virtual SmallDefinitionArray FindTypeMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, CVisitSet& VisitSet) const { return {}; }

    // CTypeBase interface.
    virtual const CNormalType& GetNormalType() const override { return *this; }

private:
    const ETypeKind _Kind;
};

// Global type: used for various kinds of types of which there are one per program: false, unit, void, any.
template<ETypeKind Kind>
class CGlobalType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = Kind;

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        if      (Kind == ETypeKind::False)          { return "false";       }
        else if (Kind == ETypeKind::True)           { return "true";        }
        else if (Kind == ETypeKind::Void)           { return "void";        }
        else if (Kind == ETypeKind::Any)            { return "any";         }
        else if (Kind == ETypeKind::Comparable)     { return "comparable";  }
        else if (Kind == ETypeKind::Logic)          { return "logic";       }
        else if (Kind == ETypeKind::Rational)       { return "rational";    }
        else if (Kind == ETypeKind::Char8)          { return "char";        }
        else if (Kind == ETypeKind::Char32)         { return "char32";      }
        else if (Kind == ETypeKind::Path)           { return "path";        }
        else if (Kind == ETypeKind::Range)          { return "$range";      }
        else if (Kind == ETypeKind::Persistable)    { return "persistable"; }
        else { ULANG_UNREACHABLE(); }
    }

    // CNormalType interface.
    virtual EComparability GetComparability() const override
    {
        if (Kind == ETypeKind::Comparable
            || Kind == ETypeKind::Logic
            || Kind == ETypeKind::Rational
            || Kind == ETypeKind::Char8
            || Kind == ETypeKind::Char32
            || Kind == ETypeKind::False)
        {
            return EComparability::ComparableAndHashable;
        }
        else if (Kind == ETypeKind::True || Kind == ETypeKind::Void)
        {
            return EComparability::Comparable;
        }
        else
        {
            return EComparability::Incomparable;
        }
    }

    virtual bool IsPersistable() const override
    {
        return Kind == Cases<
            ETypeKind::Void,
            ETypeKind::Logic,
            ETypeKind::Char8,
            ETypeKind::Char32,
            ETypeKind::Persistable>;
    }

    virtual bool IsExplicitlyCastable() const override
    {
        return Kind == ETypeKind::False;
    }

    virtual bool IsExplicitlyConcrete() const override
    {
        return Kind == ETypeKind::False;
    }

    virtual bool CanBeCustomAccessorDataType() const override
    {
        return Kind == Cases<
            ETypeKind::Logic,
            ETypeKind::Rational,
            ETypeKind::Char8,
            ETypeKind::Char32
            >;
    }

    virtual bool CanBePredictsVarDataType() const override
    {
        return Kind == Cases<
            ETypeKind::Logic
            >;
    }

private:
    CGlobalType(CSemanticProgram& Program): CNormalType(StaticTypeKind, Program) {}
    
    friend class CSemanticProgram;
};

using CFalseType = CGlobalType<ETypeKind::False>;
using CTrueType = CGlobalType<ETypeKind::True>;
using CVoidType = CGlobalType<ETypeKind::Void>;
using CAnyType = CGlobalType<ETypeKind::Any>;
using CComparableType = CGlobalType<ETypeKind::Comparable>;
using CLogicType = CGlobalType<ETypeKind::Logic>;
using CRationalType = CGlobalType<ETypeKind::Rational>;
using CChar8Type = CGlobalType<ETypeKind::Char8>;
using CChar32Type = CGlobalType<ETypeKind::Char32>;
using CPathType = CGlobalType<ETypeKind::Path>;
using CRangeType = CGlobalType<ETypeKind::Range>;
using CPersistableType = CGlobalType<ETypeKind::Persistable>;

class CTypeType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Type;

    CTypeType(CSemanticProgram& Program, const CTypeBase* NegativeType, const CTypeBase* PositiveType)
        : CNormalType(StaticTypeKind, Program)
        , _NegativeType(NegativeType)
        , _PositiveType(PositiveType)
    {
    }

    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    virtual SmallDefinitionArray FindInstanceMember(
        const CSymbol& MemberName,
        EMemberOrigin Origin,
        const SQualifier& Qualifier,
        const CAstPackage* ContextPackage,
        CVisitSet& VisitSet) const override
    {
        return PositiveType()->GetNormalType().FindTypeMember(MemberName, Origin, Qualifier, VisitSet);
    }

    const CTypeBase* NegativeType() const { return _NegativeType; }

    const CTypeBase* PositiveType() const { return _PositiveType; }

    bool IsPersistable() const override { return false; }

    bool IsExplicitlyCastable() const override { return false; }

    bool IsCastableSubtype() const { return _PositiveType->GetNormalType().IsExplicitlyCastable(); }

    bool IsExplicitlyConcrete() const override { return false; }

    bool IsConcreteSubtype() const { return _PositiveType->GetNormalType().IsExplicitlyConcrete(); }

    struct Key
    {
        const CTypeBase* NegativeType;
        const CTypeBase* PositiveType;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return
                Left.NegativeType == Right.NegativeType &&
                Left.PositiveType == Right.PositiveType;
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return
                Left.NegativeType != Right.NegativeType ||
                Left.PositiveType != Right.PositiveType;
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            if (Left.NegativeType == Right.NegativeType)
            {
                return Left.PositiveType < Right.PositiveType;
            }
            return Left.NegativeType < Right.NegativeType;
        }
    };

    operator Key() const
    {
        return {_NegativeType, _PositiveType};
    }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }

private:
    const CTypeBase* _NegativeType;
    const CTypeBase* _PositiveType;
};

class CCastableType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Castable;

    CCastableType(CSemanticProgram& Program, const CTypeBase& SuperType)
        : CNormalType(StaticTypeKind, Program), _SuperType(&SuperType)
    {
    }

    virtual const CTypeBase* GetInnerType() const override
    {
        return _SuperType->GetNormalType().GetInnerType();
    }

    const CTypeBase& SuperType() const
    {
        return *_SuperType;
    }

    // Needed for map insertion
    struct Key
    {
        const CTypeBase* SuperType;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return Left.SuperType == Right.SuperType;
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return Left.SuperType != Right.SuperType;
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            return Left.SuperType < Right.SuperType;
        }
    };

    operator Key() const { return {_SuperType}; }

    virtual CUTF8String AsCodeRecursive(
        ETypeSyntaxPrecedence OuterPrecedence,
        TArray<const CFlowType*>& VisitedFlowTypes,
        bool bLinkable,
        ETypeStringFlag Flag) const
    {
        return _SuperType->AsCodeRecursive(OuterPrecedence, VisitedFlowTypes, bLinkable, Flag);
    }

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return true; }
    
    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }

    virtual SmallDefinitionArray FindInstanceMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const override
    {
        return _SuperType->GetNormalType().FindInstanceMember(MemberName, Origin, Qualifier, ContextPackage, VisitSet);
    }
    virtual SmallDefinitionArray FindTypeMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, CVisitSet& VisitSet) const override
    {
        return _SuperType->GetNormalType().FindTypeMember(MemberName, Origin, Qualifier, VisitSet);
    }

protected:
    const CTypeBase* _SuperType;
};

class CConcreteType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Concrete;

    CConcreteType(CSemanticProgram& Program, const CTypeBase& SuperType)
        : CNormalType(StaticTypeKind, Program), _SuperType(&SuperType)
    {
    }

    virtual const CTypeBase* GetInnerType() const override
    {
        return _SuperType->GetNormalType().GetInnerType();
    }

    const CTypeBase& SuperType() const
    {
        return *_SuperType;
    }

    // Needed for map insertion
    struct Key
    {
        const CTypeBase* SuperType;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return Left.SuperType == Right.SuperType;
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return Left.SuperType != Right.SuperType;
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            return Left.SuperType < Right.SuperType;
        }
    };

    operator Key() const { return { _SuperType }; }

    virtual CUTF8String AsCodeRecursive(
        ETypeSyntaxPrecedence OuterPrecedence,
        TArray<const CFlowType*>& VisitedFlowTypes,
        bool bLinkable,
        ETypeStringFlag Flag) const
    {
        return _SuperType->AsCodeRecursive(OuterPrecedence, VisitedFlowTypes, bLinkable, Flag);
    }

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return false; }

    virtual bool IsExplicitlyConcrete() const override { return true; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }

    virtual SmallDefinitionArray FindInstanceMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const override
    {
        return _SuperType->GetNormalType().FindInstanceMember(MemberName, Origin, Qualifier, ContextPackage, VisitSet);
    }
    virtual SmallDefinitionArray FindTypeMember(const CSymbol& MemberName, EMemberOrigin Origin, const SQualifier& Qualifier, CVisitSet& VisitSet) const override
    {
        return _SuperType->GetNormalType().FindTypeMember(MemberName, Origin, Qualifier, VisitSet);
    }

protected:
    const CTypeBase* _SuperType;
};


/// Class defining instance and class objects
class CNominalType : public CNormalType
{
public:
    CNominalType(ETypeKind Kind, CSemanticProgram& Program): CNormalType(Kind, Program) {} 

    virtual const CDefinition* Definition() const = 0;

    // CTypeBase interface.
    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    // CNormalType interface.
    virtual const CNominalType* AsNominalType() const override  { return this; }
};

class CInvariantValueType : public CNormalType
{
public:
    CInvariantValueType(ETypeKind Kind, CSemanticProgram& Program, const CTypeBase* NegativeValueType, const CTypeBase* PositiveValueType)
        : CNormalType(Kind, Program)
        , _NegativeValueType(NegativeValueType)
        , _PositiveValueType(PositiveValueType)
    {
    }

    const CTypeBase* NegativeValueType() const { return _NegativeValueType; }

    const CTypeBase* PositiveValueType() const { return _PositiveValueType; }

    // CNormalType interface.
    virtual const CTypeBase* GetInnerType() const override { return PositiveValueType()->GetNormalType().GetInnerType(); }

    struct Key
    {
        const CTypeBase* NegativeValueType;
        const CTypeBase* PositiveValueType;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return
                Left.NegativeValueType == Right.NegativeValueType &&
                Left.PositiveValueType == Right.PositiveValueType;
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return
                Left.NegativeValueType != Right.NegativeValueType ||
                Left.PositiveValueType != Right.PositiveValueType;
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            if (Left.NegativeValueType < Right.NegativeValueType)
            {
                return true;
            }
            if (Right.NegativeValueType < Left.NegativeValueType)
            {
                return false;
            }
            return Left.PositiveValueType < Right.PositiveValueType;
        }
    };

    operator Key() const
    {
        return {_NegativeValueType, _PositiveValueType};
    }

protected:
    const CTypeBase* _NegativeValueType;
    const CTypeBase* _PositiveValueType;
};

/**
 * Represents a pointer to mutable inner type.
 **/
class CPointerType : public CInvariantValueType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Pointer;

    UE_API CPointerType(CSemanticProgram&, const CTypeBase* NegativeValueType, const CTypeBase* PositiveValueType);

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        return CUTF8String(
            "^%s",
            PositiveValueType()->AsCodeRecursive(ETypeSyntaxPrecedence::Call, VisitedFlowTypes, bLinkable, Flag).AsCString());
    }

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return false; }

    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }
};

/**
 * Represents a reference to (possibly mutable) inner type.
 **/
class CReferenceType : public CInvariantValueType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Reference;

    UE_API CReferenceType(CSemanticProgram&, const CTypeBase* NegativeValueType, const CTypeBase* PositiveValueType);

    // CNormalType interface.
    virtual const CTypeBase* GetReferenceValueType() const override { return PositiveValueType(); }

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        return CUTF8String(
            "ref %s",
            PositiveValueType()->AsCodeRecursive(ETypeSyntaxPrecedence::Call, VisitedFlowTypes, bLinkable, Flag).AsCString());
    }

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return false; }
    
    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; };
};

/**
 * Abstract type that has an additional sub-type representing a value (ex: List)
 **/
class CValueType : public CNormalType
{
public:
    CValueType(ETypeKind Kind, CSemanticProgram& Program, const CTypeBase* ValueType) : CNormalType(Kind, Program), _ValueType(ValueType) {}

    // CNormalType interface.
    virtual const CTypeBase* GetInnerType() const override { return _ValueType->GetNormalType().GetInnerType(); }

    // Needed for map insertion
    operator CTypeBase const* () const { return _ValueType; }

protected:
    const CTypeBase* _ValueType;
};

/**
 * Option type
 */
class COptionType : public CValueType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Option;

    UE_API COptionType(CSemanticProgram& Program, const CTypeBase* ValueType);

    const CTypeBase* GetValueType() const { return _ValueType; }

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        return CUTF8String("?%s", _ValueType->AsCodeRecursive(ETypeSyntaxPrecedence::Call, VisitedFlowTypes, bLinkable, Flag).AsCString());
    }

    virtual bool CanBeCustomAccessorDataType() const override { return GetValueType()->GetNormalType().CanBeCustomAccessorDataType(); }
    virtual bool CanBePredictsVarDataType() const override { return GetValueType()->GetNormalType().CanBePredictsVarDataType(); }

    // CNormalType interface.
    virtual EComparability GetComparability() const override { return _ValueType->GetNormalType().GetComparability(); }
    virtual bool IsPersistable() const override { return _ValueType->GetNormalType().IsPersistable(); }
    virtual bool IsExplicitlyCastable() const override { return false; }
    virtual bool IsExplicitlyConcrete() const override { return false; }
};

/**
 * A parametric type of arrays with a specific element type: []t where t:type
 **/
class CArrayType : public CValueType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Array;

    CArrayType(CSemanticProgram& Program, const CTypeBase* ElementType)
    : CValueType(ETypeKind::Array, Program, ElementType)
    {}

    const CTypeBase* GetElementType() const { return _ValueType; }
    
    // Returns whether the type is string, i.e. []char8.
    bool IsStringType() const
    {
        return GetElementType()->GetNormalType().IsA<CChar8Type>();
    }

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        return CUTF8String("[]%s", GetElementType()->AsCodeRecursive(ETypeSyntaxPrecedence::Call, VisitedFlowTypes, bLinkable, Flag).AsCString());
    }
    virtual bool CanBeCustomAccessorDataType() const override { return _ValueType->CanBeCustomAccessorDataType(); }
    virtual bool CanBePredictsVarDataType() const override { return GetElementType()->GetNormalType().CanBePredictsVarDataType(); }

    // CNormalType interface.
    virtual EComparability GetComparability() const override
    {
        if (IsStringType())
        {
            // if the element type is char8, this is supported because our current backend
            // uses FVerseStringProperty for that instead of FArrayProperty
            return EComparability::ComparableAndHashable;
        }
        else if (GetElementType()->GetNormalType().GetComparability() != EComparability::Incomparable)
        {
            // FArrayProperty doesn't support hashing. See SOL-2126.
            return EComparability::Comparable;
        }
        else
        {
            return EComparability::Incomparable;
        }
    }

    virtual bool IsPersistable() const override
    {
        return GetElementType()->GetNormalType().IsPersistable();
    }

    virtual bool IsExplicitlyCastable() const override
    {
        return false;
    }

    virtual bool IsExplicitlyConcrete() const override
    {
        return false;
    }
};

/**
 * A parametric type of generators with a specific element type: generator(t) where t:type
 **/
class CGeneratorType : public CValueType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Generator;

    CGeneratorType(CSemanticProgram& Program, const CTypeBase* ElementType)
        : CValueType(ETypeKind::Generator, Program, ElementType)
    {}

    const CTypeBase* GetElementType() const { return _ValueType; }

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        return CUTF8String("generator(%s)", GetElementType()->AsCodeRecursive(ETypeSyntaxPrecedence::Call, VisitedFlowTypes, bLinkable, Flag).AsCString());
    }

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return false; }

    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }
};

/**
 * A parametric type of maps with specific key and value types: [t]u where t&u:type
 */
class CMapType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Map;

    CMapType(CSemanticProgram& Program, const CTypeBase& KeyType, const CTypeBase& ValueType, bool bWeak)
        : CNormalType(ETypeKind::Map, Program)
        , _KeyType(&KeyType)
        , _ValueType(&ValueType)
        , _bWeak(bWeak)
    {
    }

    const CTypeBase* GetKeyType() const
    {
        return _KeyType;
    }

    const CTypeBase* GetValueType() const
    {
        return _ValueType;
    }

    bool IsWeak() const
    {
        return _bWeak;
    }

    virtual EComparability GetComparability() const override
    {
        if (!_bWeak &&
            GetKeyType()->GetNormalType().GetComparability() != EComparability::Incomparable &&
            GetValueType()->GetNormalType().GetComparability() != EComparability::Incomparable)
        {
            // FMapProperty doesn't support hashing. See SOL-2126
            return EComparability::Comparable;
        }
        else
        {
            return EComparability::Incomparable;
        }
    }

    virtual bool IsPersistable() const override
    {
        return
            !_bWeak &&
            GetKeyType()->GetNormalType().IsPersistable() &&
            GetValueType()->GetNormalType().IsPersistable();
    }

    virtual bool IsExplicitlyCastable() const override
    {
        return false;
    }

    virtual bool IsExplicitlyConcrete() const override
    {
        return false;
    }

    virtual bool CanBePredictsVarDataType() const override
    {
        return !_bWeak
            && _KeyType->GetNormalType().CanBePredictsVarDataType()
            && _ValueType->GetNormalType().CanBePredictsVarDataType();
    }

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        if (_bWeak)
        {
            return CUTF8String(
                "weak_map(%s, %s)",
                GetKeyType()->AsCodeRecursive(ETypeSyntaxPrecedence::Min, VisitedFlowTypes, bLinkable, Flag).AsCString(),
                GetValueType()->AsCodeRecursive(ETypeSyntaxPrecedence::Min, VisitedFlowTypes, bLinkable, Flag).AsCString());
        }
        return CUTF8String(
            "[%s]%s",
            GetKeyType()->AsCodeRecursive(ETypeSyntaxPrecedence::Min, VisitedFlowTypes, bLinkable, Flag).AsCString(),
            GetValueType()->AsCodeRecursive(ETypeSyntaxPrecedence::Call, VisitedFlowTypes, bLinkable, Flag).AsCString());
    }

    virtual bool CanBeCustomAccessorDataType() const override { return _ValueType->CanBeCustomAccessorDataType(); }

    struct SKey
    {
        const CTypeBase* _KeyType;
        const CTypeBase* _ValueType;
        bool _bWeak;

        friend bool operator==(const SKey& Left, const SKey& Right)
        {
            return Left._KeyType == Right._KeyType && Left._ValueType == Right._ValueType && Left._bWeak == Right._bWeak;
        }

        friend bool operator!=(const SKey& Left, const SKey& Right)
        {
            return !(Left == Right);
        }

        friend bool operator<(const SKey& Left, const SKey& Right)
        {
            if (Left._KeyType < Right._KeyType)
            {
                return true;
            }
            if (Right._KeyType < Left._KeyType)
            {
                return false;
            }
            if (Left._ValueType < Right._ValueType)
            {
                return true;
            }
            if (Right._ValueType < Left._ValueType)
            {
                return false;
            }
            return Left._bWeak < Right._bWeak;
        }
    };

    operator SKey() const
    {
        return SKey{_KeyType, _ValueType, _bWeak};
    }

private:
    const CTypeBase* _KeyType;
    const CTypeBase* _ValueType;
    bool _bWeak;
};

class CTupleType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Tuple;

    using ElementArray = TArrayG<const CTypeBase*, TInlineElementAllocator<4>>;

    CTupleType(CSemanticProgram& Program, ElementArray&& Elements, int32_t FirstNamedIndex)
        : CNormalType(ETypeKind::Tuple, Program)
        , _Elements(Move(Elements))
        , _FirstNamedIndex(FirstNamedIndex)
    {}

    bool TryMarkVisited(CVisitSet& VisitSet) const { return VisitSet.TryVisit(_LastVisitKey); }

    int32_t Num() const { return _Elements.Num(); }
    const CTypeBase* operator[](int32_t Index) const { return _Elements[Index]; }
    const ElementArray& GetElements() const { return _Elements; }
    UE_API ElementArray ElementsWithSortedNames() const;

    UE_API const CNamedType* FindNamedType(CSymbol Name) const;

    int32_t GetFirstNamedIndex() const { return _FirstNamedIndex; }
    int32_t NumNonNamedElements() const { return GetFirstNamedIndex(); }

    // CTypeBase interface.
    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;
    UE_API virtual CUTF8String AsParamsCode(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool WithColon, ETypeStringFlag Flag) const override;
    UE_API CUTF8String AsParamsCode(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool WithColon, bool bLinkable, ETypeStringFlag Flag) const;
    virtual bool CanBeCustomAccessorDataType() const override { return false; }

    // CNormalType interface.
    UE_API virtual EComparability GetComparability() const override;
    UE_API virtual bool IsPersistable() const override;
    virtual bool IsExplicitlyCastable() const override { return false; }
    virtual bool IsExplicitlyConcrete() const override { return false; }

private:
    ElementArray _Elements;

    int32_t _FirstNamedIndex;

    // Used to detect reentrant visits to a tuple.
    CVisitKey _LastVisitKey;
};

class CFunctionType : public CNormalType
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Function;

    using ParamTypes = TRangeView<CTypeBase const* const*, CTypeBase const* const*>;

    CFunctionType(
        CSemanticProgram& Program,
        const CTypeBase& ParamsType,
        const CTypeBase& ReturnType,
        const SEffectSet Effects,
        bool bClosed,
        TArray<const CTypeVariable*>&& TypeVariables = {},
        bool bImplicitlySpecialized = false)
        : CNormalType(ETypeKind::Function, Program)
        , _ParamsType(&ParamsType)
        , _ReturnType(ReturnType)
        , _Effects(Effects)
        , _bClosed(bClosed)
        , _TypeVariables(Move(TypeVariables))
        , _bImplicitlySpecialized(bImplicitlySpecialized)
    {
        for (const CTypeVariable* TypeVariable : _TypeVariables)
        {
            ULANG_ASSERT(TypeVariable);
        }
    }

    const CTypeBase& GetParamsType() const                 { return *_ParamsType; }
    const CTypeBase& GetReturnType() const                 { return _ReturnType; }
    SEffectSet GetEffects() const                          { return _Effects; }
    bool IsClosed() const                                  { return _bClosed; }
    bool ImplicitlySpecialized() const                     { return _bImplicitlySpecialized; }
    const TArray<const CTypeVariable*>& GetTypeVariables() const { return _TypeVariables; }

    static UE_API const CTypeBase* GetOrCreateParamType(CSemanticProgram&, CTupleType::ElementArray&& ParamTypes);

    static UE_API const CTypeBase* GetOrCreateParamType(CSemanticProgram&, CTupleType::ElementArray&& ParamTypes, int32_t FirstNamedIndex);

    static ParamTypes AsParamTypes(CTypeBase const* const& Type)
    {
        if (const CTupleType* TupleType = Type->GetNormalType().AsNullable<CTupleType>())
        {
            return ParamTypes(TupleType->GetElements());
        }
        return SingletonRangeView(Type);
    }

    ParamTypes GetParamTypes() const
    {
        return AsParamTypes(_ParamsType);
    }

    UE_API void BuildTypeVariableCode(CUTF8StringBuilder& Builder, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const;
    void BuildTypeVariableCode(CUTF8StringBuilder& Builder, ETypeStringFlag Flag = ETypeStringFlag::Simple) const
    {
        TArray<const CFlowType*> VisitedFlowTypes;
        BuildTypeVariableCode(Builder, VisitedFlowTypes, false, Flag);
    }

    UE_API void BuildEffectAttributeCode(CUTF8StringBuilder& Builder) const;
    UE_API void BuildParameterBlockCode(CUTF8StringBuilder& Builder, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const;

    // CTypeBase interface.
    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return false; }
    
    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }

    UE_API bool CanBeCalledFromPredicts() const;

private:
    const CTypeBase* _ParamsType;
    const CTypeBase& _ReturnType;
    SEffectSet _Effects;
    bool _bClosed;
    TArray<const CTypeVariable*> _TypeVariables;
    bool _bImplicitlySpecialized;
};

enum class ETypePolarity : char { Negative, Positive };

inline ETypePolarity FlipPolarity(ETypePolarity Polarity)
{
    switch (Polarity)
    {
    case ETypePolarity::Negative: return ETypePolarity::Positive;
    case ETypePolarity::Positive: return ETypePolarity::Negative;
    default: ULANG_UNREACHABLE();
    }
}

class CFlowType : public CTypeBase
{
public:
    CFlowType(CSemanticProgram& Program, ETypePolarity Polarity, const CTypeBase* Child)
        : CTypeBase(Program)
        , _Polarity(Polarity)
        , _Child(Child)
    {
    }

    UE_API ETypePolarity Polarity() const;

    UE_API const CTypeBase* GetChild() const;

    UE_API void SetChild(const CTypeBase*) const;

    TSet<const CFlowType*>& FlowEdges() const
    {
        return _FlowEdges;
    }

    UE_API void AddFlowEdge(const CFlowType*) const;

    UE_API void EmptyFlowEdges() const;

    UE_API virtual const CNormalType& GetNormalType() const override;

    virtual CFlowType* AsFlowType() override { return this; }

    virtual const CFlowType* AsFlowType() const override { return this; }

    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    virtual bool CanBeCustomAccessorDataType() const override { return false; }

private:
    ETypePolarity _Polarity;
    mutable const CTypeBase* _Child;
    mutable TSet<const CFlowType*> _FlowEdges;
};

struct STypeVariableSubstitution
{
    const CTypeVariable* _TypeVariable;
    const CTypeBase* _NegativeType;
    const CTypeBase* _PositiveType;

    STypeVariableSubstitution(const CTypeVariable* TypeVariable, const CTypeBase* NegativeType, const CTypeBase* PositiveType)
        : _TypeVariable(TypeVariable)
        , _NegativeType(NegativeType)
        , _PositiveType(PositiveType)
    {
    }

    friend bool operator==(const STypeVariableSubstitution& Left, const STypeVariableSubstitution& Right)
    {
        return
            Left._TypeVariable == Right._TypeVariable &&
            Left._NegativeType == Right._NegativeType &&
            Left._PositiveType == Right._PositiveType;
    }

    friend bool operator<(const STypeVariableSubstitution& Left, const STypeVariableSubstitution& Right)
    {
        if (Left._TypeVariable < Right._TypeVariable)
        {
            return true;
        }
        else if (Right._TypeVariable < Left._TypeVariable)
        {
            return false;
        }

        if (Left._NegativeType < Right._NegativeType)
        {
            return true;
        }
        else if (Right._NegativeType < Left._NegativeType)
        {
            return false;
        }

        return Left._PositiveType < Right._PositiveType;
    }
};

struct SInstantiatedTypeVariable
{
    const CTypeBase* _NegativeType;
    const CTypeBase* _PositiveType;

    SInstantiatedTypeVariable(const CTypeBase* NegativeType, const CTypeBase* PositiveType)
        : _NegativeType(NegativeType)
        , _PositiveType(PositiveType)
    {
    }

    friend bool operator==(const SInstantiatedTypeVariable& Left, const SInstantiatedTypeVariable& Right)
    {
        return
            Left._NegativeType == Right._NegativeType &&
            Left._PositiveType == Right._PositiveType;
    }
};

/// Type representing an instantiation of some underlying type.  This is used to
/// lazily evaluate expensive type instantiation.
class CInstantiatedType : public CTypeBase
{
    virtual const CNormalType& GetNormalType() const override
    {
        if (!_NormalType)
        {
            _NormalType = &CreateNormalType();
        }
        return *_NormalType;
    }

    // CTypeBase interface.
    virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override
    {
        return GetNormalType().AsCodeRecursive(OuterPrecedence, VisitedFlowTypes, bLinkable, Flag);
    }

protected:
    CInstantiatedType(CSemanticProgram& Program, ETypePolarity Polarity, TArray<STypeVariableSubstitution> Arguments)
        : CTypeBase(Program)
        , _Polarity(Polarity)
        , _Substitutions(Move(Arguments))
    {
    }

    virtual ~CInstantiatedType() = default;

    virtual const CNormalType& CreateNormalType() const = 0;

    ETypePolarity GetPolarity() const { return _Polarity; }

    const TArray<STypeVariableSubstitution>& GetSubstitutions() const { return _Substitutions; }

private:
    ETypePolarity _Polarity;

    TArray<STypeVariableSubstitution> _Substitutions;

    mutable const CNormalType* _NormalType = nullptr;
};

class CNamedType : public CValueType
{
public:
    static constexpr ETypeKind StaticTypeKind = ETypeKind::Named;

    CNamedType(CSemanticProgram& Program, CSymbol Name, const CTypeBase* ValueType, bool HasDefault)
        : CValueType(ETypeKind::Named, Program, ValueType)
        , _Name(Name)
        , _HasValue(HasDefault)
    {
    }

    CSymbol GetName() const { return _Name; }

    const CTypeBase* GetValueType() const { return _ValueType; }

    bool HasValue() const { return _HasValue; }

    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    UE_API const CTupleType& ToTupleType() const;

    virtual CNamedType* AsNamedType() override { return this; }

    virtual const CNamedType* AsNamedType() const override { return this; }

    struct Key
    {
        CSymbol Name;
        const CTypeBase* ValueType;
        bool HasValue;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return
                Left.Name == Right.Name &&
                Left.ValueType == Right.ValueType &&
                Left.HasValue == Right.HasValue;
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return
                Left.Name != Right.Name ||
                Left.ValueType != Right.ValueType ||
                Left.HasValue != Right.HasValue;
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            if (Left.Name < Right.Name)
            {
                return true;
            }
            if (Right.Name < Left.Name)
            {
                return false;
            }
            if (Left.ValueType < Right.ValueType)
            {
                return true;
            }
            if (Right.ValueType < Left.ValueType)
            {
                return false;
            }
            return Left.HasValue < Right.HasValue;
        }
    };

    operator Key() const
    {
        return {_Name, _ValueType, _HasValue};
    }

    virtual bool IsPersistable() const override { return false; }

    virtual bool IsExplicitlyCastable() const override { return false; }
    
    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return false; }

private:
    CSymbol _Name;
    bool _HasValue;
};

class CIntType : public CNormalType
{
public:
    static constexpr ETypeKind StaticTypeKind = ETypeKind::Int;

    CIntType(CSemanticProgram& Program, const FIntOrNegativeInfinity& Min, const FIntOrPositiveInfinity& Max)
        : CNormalType(StaticTypeKind, Program)
        , _MinInclusive(Min)
        , _MaxInclusive(Max)
    {
    }

    const FIntOrNegativeInfinity& GetMin() const { return _MinInclusive; }
    const FIntOrPositiveInfinity& GetMax() const { return _MaxInclusive; }

    bool IsInhabitable() const { return GetMin() <= GetMax(); }

    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    virtual EComparability GetComparability() const override { return EComparability::ComparableAndHashable; }

    virtual bool IsPersistable() const override { return true; }
    virtual bool IsExplicitlyCastable() const override { return false; }
    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return true; }
    virtual bool CanBePredictsVarDataType() const override { return true; }

    struct Key final
    {
        const FIntOrNegativeInfinity& _MinInclusive;
        const FIntOrPositiveInfinity& _MaxInclusive;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return
                (Left._MinInclusive == Right._MinInclusive) && (Left._MaxInclusive == Right._MaxInclusive);
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return
                (Left._MinInclusive != Right._MinInclusive) || (Left._MaxInclusive != Right._MaxInclusive);
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            if (Left._MinInclusive < Right._MinInclusive)
            {
                return true;
            }
            else if (Right._MinInclusive < Left._MinInclusive)
            {
                return false;
            }

            return Left._MaxInclusive < Right._MaxInclusive;
        }
    };

    operator Key() const
    {
        return { _MinInclusive, _MaxInclusive };
    }

private:
    FIntOrNegativeInfinity _MinInclusive;
    FIntOrPositiveInfinity _MaxInclusive;
};

// the float type is a special form of CFloatType where _MaxInclusive is NaN. The only other way NaN can be encoded is for the NaN literal intrinsic.
// Given these constraints on NaN, we simpify our implementation by turning all doubles into a total order via CMath::FloatRanking.
class CFloatType : public CNormalType
{
public:
    static constexpr ETypeKind StaticTypeKind = ETypeKind::Float;

    CFloatType(CSemanticProgram& Program, double Min, double Max, int64_t MinRanking, int64_t MaxRanking)
        : CNormalType(StaticTypeKind, Program)
        , _MinInclusive(Min)
        , _MaxInclusive(Max)
        , _MinRanking(MinRanking)
        , _MaxRanking(MaxRanking)
    {
    }

    double GetMin() const { return _MinInclusive; }
    double GetMax() const { return _MaxInclusive; }
    int64_t MinRanking() const { return _MinRanking; }
    int64_t MaxRanking() const { return _MaxRanking; }

    bool IsInhabitable() const { return _MinRanking <= _MaxRanking; }
    bool IsIntrinsicFloatType() const { return std::isnan(GetMax()) && GetMin() == -std::numeric_limits<double>::infinity(); }

    // The only reason we preserve the "original" doubles is for AsCode.
    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;

    virtual EComparability GetComparability() const override { return EComparability::ComparableAndHashable; }
    virtual bool IsPersistable() const override { return true; }
    virtual bool IsExplicitlyCastable() const override { return false; }
    virtual bool IsExplicitlyConcrete() const override { return false; }

    virtual bool CanBeCustomAccessorDataType() const override { return true; }
    virtual bool CanBePredictsVarDataType() const override { return true; }

    struct Key final
    {
        int64_t _MinRanking;
        int64_t _MaxRanking;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return
                (Left._MinRanking == Right._MinRanking) && (Left._MaxRanking == Right._MaxRanking);
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return
                (Left._MinRanking != Right._MinRanking) || (Left._MaxRanking != Right._MaxRanking);
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            if (Left._MinRanking < Right._MinRanking)
            {
                return true;
            }
            else if (Right._MinRanking < Left._MinRanking)
            {
                return false;
            }

            return Left._MaxRanking < Right._MaxRanking;
        }
    };

    operator Key() const
    {
        return { _MinRanking, _MaxRanking };
    }

private:
    double _MinInclusive;
    double _MaxInclusive;
    int64_t _MinRanking;
    int64_t _MaxRanking;
};

struct CTypeBase::CUniqueTupleTypeWithPointeeEquality final
{
    template<typename... CtorArgsType>
    CUniqueTupleTypeWithPointeeEquality(CtorArgsType&&... CtorArgs) :
        Payload(TUPtr<CTupleType>::New(uLang::ForwardArg<CtorArgsType>(CtorArgs)...)) {
    }

    operator CTupleType& () const
    {
        return *Payload;
    }

    bool operator==(const CUniqueTupleTypeWithPointeeEquality& Other) const
    {
        return
            Other.Payload->GetElements() == Payload->GetElements() &&
            Other.Payload->GetFirstNamedIndex() == Payload->GetFirstNamedIndex();
    }

    friend uint32_t GetTypeHash(const CUniqueTupleTypeWithPointeeEquality& TupleType)
    {
        uint32_t SmooshedHash = TupleType.Payload->GetFirstNamedIndex();

        for (const CTypeBase* const Element : TupleType.Payload->GetElements())
        {
            SmooshedHash = HashCombineFast(SmooshedHash, GetTypeHash(Element));
        }

        return SmooshedHash;
    }

private:
    TUPtr<CTupleType> Payload;
};

struct CTypeBase::CUniqueFunctionTypeWithPointeeEquality final
{
    template<typename... CtorArgsType>
    CUniqueFunctionTypeWithPointeeEquality(CtorArgsType&&... CtorArgs) :
        Payload(TUPtr<CFunctionType>::New(uLang::ForwardArg<CtorArgsType>(CtorArgs)...)) {
    }

    operator CFunctionType& () const
    {
        return *Payload;
    }

    bool operator==(const CUniqueFunctionTypeWithPointeeEquality& Other) const
    {
        return
            Other.Payload->GetEffects() == Payload->GetEffects() &&
            Other.Payload->IsClosed() == Payload->IsClosed() &&
            &Other.Payload->GetParamsType() == &Payload->GetParamsType() &&
            &Other.Payload->GetReturnType() == &Payload->GetReturnType() &&
            Other.Payload->GetTypeVariables() == Payload->GetTypeVariables() &&
            Other.Payload->ImplicitlySpecialized() == Payload->ImplicitlySpecialized();
    }

    friend uint32_t GetTypeHash(const CUniqueFunctionTypeWithPointeeEquality& FunctionType)
    {
        const uint32_t Hashes[] = {
            GetTypeHash(FunctionType.Payload->GetEffects()),
            GetTypeHash(FunctionType.Payload->IsClosed()),
            GetTypeHash(&FunctionType.Payload->GetParamsType()),
            GetTypeHash(&FunctionType.Payload->GetReturnType()),
            GetTypeHash(FunctionType.Payload->GetTypeVariables()),
            GetTypeHash(FunctionType.Payload->ImplicitlySpecialized()),
        };

        uint32_t SmooshedHash = 0;

        for (const uint32_t Hash : Hashes)
        {
            SmooshedHash = HashCombineFast(SmooshedHash, Hash);
        }

        return SmooshedHash;
    }
    
private:
    TUPtr<CFunctionType> Payload;
};

struct STypeVariablePolarity
{
    const CTypeVariable* TypeVariable;
    ETypePolarity Polarity;

    friend bool operator<(const STypeVariablePolarity& Left, const STypeVariablePolarity& Right)
    {
        if (Left.TypeVariable < Right.TypeVariable)
        {
            return true;
        }
        if (Right.TypeVariable < Left.TypeVariable)
        {
            return false;
        }
        return Left.Polarity < Right.Polarity;
    }
};

using STypeVariablePolarities = TArray<STypeVariablePolarity>;

struct SNormalTypePolarity
{
    const CNormalType* NormalType;
    const ETypePolarity Polarity;

    friend bool operator==(const SNormalTypePolarity& Left, const SNormalTypePolarity& Right)
    {
        return Left.NormalType == Right.NormalType && Left.Polarity == Right.Polarity;
    }
};

/**
 * Helper utilities for managing different types.
 **/
namespace SemanticTypeUtils
{
    VERSECOMPILER_API TArray<STypeVariableSubstitution> Instantiate(const TArray<const CTypeVariable*>& TypeVariables, const uint32_t UploadedAtFnVersion);

    VERSECOMPILER_API const CTypeBase* Substitute(const CTypeBase&, ETypePolarity Polarity, const TArray<STypeVariableSubstitution>& InstTypeVariables);

    VERSECOMPILER_API const CFunctionType* Instantiate(const CFunctionType* FunctionType, const uint32_t UploadedAtFnVersion);

    /// Replace all types with equivalent representations with a single
    /// canonical type - the type used when emitting code.  In particular,
    /// type variables are erased.
    VERSECOMPILER_API const CTypeBase& Canonicalize(const CTypeBase&);

    VERSECOMPILER_API const CTypeBase& Canonicalize(const CTypeBase&, ETypePolarity);

    VERSECOMPILER_API const CFunctionType& Canonicalize(const CFunctionType&);

    VERSECOMPILER_API const CFunctionType& Canonicalize(const CFunctionType&, ETypePolarity);

    VERSECOMPILER_API const CTupleType& Canonicalize(const CTupleType&);

    VERSECOMPILER_API const CTupleType& Canonicalize(const CTupleType&, ETypePolarity);

    VERSECOMPILER_API const CTypeBase& AsPolarity(const CTypeBase&, const TArray<SInstantiatedTypeVariable>&, ETypePolarity);
    VERSECOMPILER_API const CTypeBase& AsPositive(const CTypeBase&, const TArray<SInstantiatedTypeVariable>&);
    VERSECOMPILER_API const CTypeBase& AsNegative(const CTypeBase&, const TArray<SInstantiatedTypeVariable>&);

    /// Constrain `PositiveType1` to be a subtype of `NegativeType2`
    VERSECOMPILER_API bool Constrain(const CTypeBase* PositiveType1, const CTypeBase* NegativeType2, const uint32_t UploadedAtFnVersion);

    /// Determine if `PositiveType1` is a subtype of `PositiveType2`
    VERSECOMPILER_API bool IsSubtype(const CTypeBase* PositiveType1, const CTypeBase* PositiveType2, const uint32_t UploadedAtFnVersion);
    
    /// Determine if `PositiveType1` is equivalent to `PositiveType2`
    VERSECOMPILER_API bool IsEquivalent(const CTypeBase* PositiveType1, const CTypeBase* PositiveType2, const uint32_t UploadedAtFnVersion);

    /// Determine if argument `PositiveType1` is a match for parameter `NegativeType2`
    VERSECOMPILER_API bool Matches(const CTypeBase* PositiveType1, const CTypeBase* NegativeType2, const uint32_t UploadedAtFnVersion);

    VERSECOMPILER_API const CTypeBase& SkipIdentityFlowType(const CFlowType&, ETypePolarity, const uint32_t UploadedAtFnVersion);

    VERSECOMPILER_API const CTypeBase& SkipIdentityFlowType(const CTypeBase&, ETypePolarity, const uint32_t UploadedAtFnVersion);

    VERSECOMPILER_API const CTypeBase& SkipEmptyFlowType(const CTypeBase&);

    /// Compute the join of Type1 and Type2: the "least" type that contains all values contained by either Type1 or Type2.
    VERSECOMPILER_API const CTypeBase* Join(const CTypeBase* Type1, const CTypeBase* Type2, const uint32_t UploadedAtFnVersion);

    /// Compute the meet of Type1 and Type2: the "greatest" type that contains only values contained by both Type1 and Type2.
    VERSECOMPILER_API const CTypeBase* Meet(const CTypeBase* Type1, const CTypeBase* Type2, const uint32_t UploadedAtFnVersion);

    /// Determine whether there two types are distinct; i.e. that there are no values that are members of both types.
    VERSECOMPILER_API bool AreDomainsDistinct(const CTypeBase* DomainType1, const CTypeBase* DomainType2, const uint32_t UploadedAtFnVersion);

    VERSECOMPILER_API bool IsUnknownType(const CTypeBase* Type);

    VERSECOMPILER_API bool IsAttributeType(const CTypeBase* Type);

    // Whether the class is a scoped access specifier. Checks the direct superclass edge rather than
    // the full subtype relation, so it can be evaluated before the inheritance closure is available.
    VERSECOMPILER_API bool IsScopedAccessSpecifier(const CClass& Class);

    VERSECOMPILER_API void ForEachType(
        const CTypeBase*, ETypePolarity,
        const TFunction<void(const CTypeBase*, ETypePolarity)>&);

    VERSECOMPILER_API void ForEachTypeRecursive(
        TArray<TPair<const CTypeBase*, ETypePolarity>>& Visited,
        const CTypeBase*, ETypePolarity,
        const TFunction<void(const CTypeBase*, ETypePolarity)>&);

    VERSECOMPILER_API void ForEachTypeRecursive(
        const CTypeBase*, ETypePolarity,
        const TFunction<void(const CTypeBase*, ETypePolarity)>&);

    VERSECOMPILER_API void VisitAllDefinitions(const CTypeBase* Type, const CAstPackage* VisitorPackage, const TFunction<void(const CDefinition&,const CSymbol&)>& Functor);

    /// Apply a function to each immediately possibly contained value's type.
    /// Note for `CFunctionType`, the function is not applied, as values of a
    /// given function type do not contain parameter or result values.
    VERSECOMPILER_API void ForEachDataType(const CTypeBase*, const TFunction<void(const CTypeBase*)>&);

    /// `ForEachDataType`, but recursive, and depth-first, top-down, including
    /// the immediately passed type.
    VERSECOMPILER_API void ForEachDataTypeRecursive(const CTypeBase*, const TFunction<void(const CTypeBase*)>&);

    // Returns whether the type is string, i.e. []char8.
    inline bool IsStringType(const CNormalType& NormalType)
    {
        return NormalType.IsA<CArrayType>()
            && NormalType.AsChecked<CArrayType>().IsStringType();
    }

    // Returns whether the type is a localizable message type
    bool IsMessageType(const CTypeBase*, uint32_t UploadedAtFnVersion);

    // Returns whether the type is agent
    bool IsAgentTypeExclusive(const CTypeBase* Type);

    // Returns whether the type is a leaderboard type
    bool IsLeaderboardType(const CTypeBase*, uint32_t UploadedAtFnVersion);

    // Returns whether the type is an entitlement type
    bool IsEntitlementType(const CTypeBase*, uint32_t UploadedAtFnVersion);

    // Returns whether a type can be used with @editable.
    // An enum is used instead of a bool to make it possible to produce a more informative error message.
    enum class EIsEditable
    {
        Yes,
        NotEditableType,
        MissingConcrete,
        CastableTypesNotEditable,
        // @HACK: corresponds to hack in SemanticTypeUtils::IsEditableClassType
        ClassifiableSubsetParametricArgumentInvalid,
    };
    VERSECOMPILER_API const char* IsEditableToCMessage(EIsEditable IsEditable);
    VERSECOMPILER_API EIsEditable IsEditableType(const uLang::CTypeBase* Type, const CAstPackage* ContextPackage);
    VERSECOMPILER_API EIsEditable IsEditableClassType(const uLang::CTypeBase* Type);

    VERSECOMPILER_API const CTypeBase* RemovePointer(const CTypeBase* Type /* can be null */, ETypePolarity Polarity);
    VERSECOMPILER_API const CTypeBase* RemoveReference(const CTypeBase* Type /* can be null */, ETypePolarity Polarity);
    VERSECOMPILER_API const CTypeBase& StripCastableAndConcrete(const CTypeBase&, ETypeConstraintFlags&);
    VERSECOMPILER_API const CNormalType& StripVariableAndConstraints(const CNormalType&);
    VERSECOMPILER_API const CNormalType& StripVariableAndConstraints(const CNormalType&, ETypeConstraintFlags& OutConstraintFlags);
    VERSECOMPILER_API CClass* EnclosingClassOfDataDefinition(const CDataDefinition* Def /* can be null */);

    VERSECOMPILER_API const CTypeBase* DecayReference(const CTypeBase*);
    VERSECOMPILER_API const CTypeBase* DecayReference(const CTypeBase&);

    VERSECOMPILER_API void FillTypeVariablePolarities(
        const CTypeBase*,
        ETypePolarity,
        STypeVariablePolarities&);
    VERSECOMPILER_API void FillTypeVariablePolaritiesImpl(
        const CTypeBase*,
        ETypePolarity,
        STypeVariablePolarities&,
        TArray<SNormalTypePolarity>& Visited);
}
}  // namespace uLang

#undef UE_API
