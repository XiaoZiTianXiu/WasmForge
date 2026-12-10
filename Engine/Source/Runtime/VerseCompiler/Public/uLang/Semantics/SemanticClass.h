// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#pragma once

#include "uLang/Semantics/ClassKind.h"
#include "uLang/Common/Containers/UniquePointer.h"
#include "uLang/Common/Containers/UniquePointerArray.h"
#include "uLang/Common/Containers/UniquePointerSet.h"
#include "uLang/Semantics/Definition.h"
#include "uLang/Semantics/Effects.h"
#include "uLang/Semantics/Attributable.h"
#include "uLang/Semantics/SemanticTypes.h"
#include "uLang/Semantics/SemanticScope.h"
#include "uLang/Common/Containers/Array.h"

#define UE_API VERSECOMPILER_API

namespace uLang
{
class CClass;
class CExprCodeBlock;
class CExprClassDefinition;
class CSemanticProgram;
class CVisitSet;

/**
 *  Unified representation of a class, interface, or struct; distinguished by _ClassKind.
 **/
class CClass : public CDefinition, public CNominalType, public CLogicalScope
{
public:
    static const ETypeKind StaticTypeKind = ETypeKind::Class;
    static const CDefinition::EKind StaticDefinitionKind = CDefinition::EKind::Class;

    //~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // Public data
    const EClassKind _ClassKind;
    CClass* _Superclass{nullptr};

    TArray<CClass*> _SuperInterfaces;

    // Analysis of a class's inheritance closure: the class itself, followed by every class and interface it transitively inherits
    // (through the superclass chain and super-interface edges).
    // If the inheritance was cyclic through the original CClass, _bCyclic=true and _OriginalAndInherited holds only the class itself.
    struct SInheritanceClosure
    {
        TArray<CClass*> _OriginalAndInherited; // This CClass, followed by all transitively inherited classes and interfaces.
        bool _bCyclic = false;                 // Whether a cycle back through the analyzed class was found while building the closure.
    };

    SEffectSet _ConstructorEffects;

    // Attributes on the class macro, like "class<unique>" (accessed via the generalized type).
    CAttributable _EffectAttributable;
    TOptional<SAccessLevel> _ConstructorAccessLevel;

    // Kept alive via IrNode's (CExprClassDefinition) Members field.
    // We don't hold a shared reference to this because the Ir tree has to be
    // destroyed before the AST.
    TArray<CExprCodeBlock*> _IrBlockClauses;

    CClass* _Generalized{this};

    TArray<STypeVariableSubstitution> _TypeVariableSubstitutions;

    struct Key final
    {
        const TArray<STypeVariableSubstitution>& _TypeVariableSubstitutions;

        friend bool operator==(const Key& Left, const Key& Right)
        {
            return
                Left._TypeVariableSubstitutions == Right._TypeVariableSubstitutions;
        }

        friend bool operator!=(const Key& Left, const Key& Right)
        {
            return
                Left._TypeVariableSubstitutions != Right._TypeVariableSubstitutions;
        }

        friend bool operator<(const Key& Left, const Key& Right)
        {
            return Left._TypeVariableSubstitutions < Right._TypeVariableSubstitutions;
        }
    };

    operator Key() const
    {
        return { _TypeVariableSubstitutions };
    }

    TURefSet<CClass, CClass::Key> _Instantiations;

    TUPtr<CClass> _OwnedNegative;

    CClass* _Negative{nullptr};

    //~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // Methods

    // Construct a positive class. Automatically creates the negative-polarity counterpart.
    UE_API CClass(
        EClassKind ClassKind,
        CScope& EnclosingScope,
        const CSymbol& Name,
        CClass* Superclass,
        TArray<CClass*>&& SuperInterfaces,
        SEffectSet ConstructorEffects,
        CClass* Generalized,
        TArray<STypeVariableSubstitution>&& TypeVariableSubstitutions = {});

    // Construct a negative class from a positive class
    UE_API explicit CClass(CClass* PositiveClass);

    using CTypeBase::GetProgram;

    UE_API const CTypeType* GetTypeType() const;

    void SetSuperclass(CClass* Superclass)
    {
        ULANG_ASSERTF(!Superclass || IsClass(), "Only classes may have a superclass");
        _Superclass = Superclass;
    }

    /// Is this type the same as or a subtype of the given type (through its superclass chain
    /// and the interfaces it implements)?
    UE_API bool IsSubtypeOf(const CClass& Type) const;

    // The inheritance closure, computed from the direct super edges on first use and cached. Asserts
    // if queried before this class and every class it inherits have initialized inheritance
    // (SetInheritanceInitialized) -- only then are all the super edges it walks final, so the cache
    // stays correct.
    UE_API const SInheritanceClosure& GetOrComputeInheritanceClosure() const;

    // Mark this class's direct super edges (_Superclass/_SuperInterfaces) as final. A subtype query
    // (which builds and caches the inheritance closure) must not run before this.
    UE_API void SetInheritanceInitialized();

    // The interfaces this type satisfies -- the interface entries of the inheritance closure, i.e. this
    // type itself if it is an interface, plus every transitively inherited interface.
    UE_API TArray<CClass*> GetImplementedInterfaces() const;

    // Is this a class (rather than an interface or struct)?
    bool IsClass() const { return _ClassKind == EClassKind::Class; }

    // Is this an interface?
    bool IsInterface() const { return _ClassKind == EClassKind::Interface; }

    /// Is this class a struct?
    bool IsStruct() const { return _ClassKind == EClassKind::Struct; }

    EClassKind GetClassKind() const { return _ClassKind; }

    bool IsNative() const { return _Generalized->CDefinition::IsNative(); }

    bool IsNativeRepresentation() const;

    UE_API bool IsAbstract() const;

    UE_API bool IsPersistent() const;

    UE_API bool IsModuleScopedVarWeakMapKey() const;

    UE_API bool IsUnique() const;

    UE_API bool HasOrInheritsVar() const;

    /// Does this class hold a concrete attribute?
    UE_API bool HasConcreteAttribute() const;

    /// Return first class in the inheritance chain that contains the concrete attribute or null
    UE_API const CClass* FindConcreteBase() const;

    /// Return topmost class in the inheritance chain that contains the concrete attribute or null
    UE_API const CClass* FindInitialConcreteBase() const;

    /// Is this class concrete either by having a concrete attribute or inheriting one
    bool IsExplicitlyConcrete() const override { return FindConcreteBase() != nullptr; }

    /// Does this class hold a castable attribute?
    UE_API bool HasCastableAttribute() const;

    /// Return first class in the inheritance chain that contains the castable attribute. Otherwise null
    UE_API const CNominalType* FindExplicitlyCastableBase() const;

    /// Is this class castable either by having a castable attribute or inheriting one
    bool IsExplicitlyCastable() const override { return FindExplicitlyCastableBase() != nullptr; }

    /// Does this class hold a <final_super_base> attribute?
    UE_API bool HasFinalSuperBaseAttribute() const;
    
    /// Does this class hold a <final_super> attribute?
    UE_API bool HasFinalSuperAttribute() const;

    // CScope interface
    virtual CSymbol GetScopeName() const override { return CNamed::GetName(); }
    virtual const CTypeBase* ScopeAsType() const override { return this; }
    virtual const CDefinition* ScopeAsDefinition() const override { return this; }
    UE_API virtual SAccessLevel GetDefaultDefinitionAccessLevel() const override;
    virtual CScope* GetNegativeScope() const override { return _Negative; }

    // CLogicalScope interface.
    UE_API virtual SmallDefinitionArray FindDefinitions(
        const CSymbol& Name,
        EMemberOrigin Origin,
        const SQualifier& Qualifier,
        const CAstPackage* ContextPackage,
        CVisitSet& VisitSet) const override;

    UE_API virtual void ForAllDefinitions(
        EMemberOrigin Origin,
        const TFunction<void(const CDefinition&)>& Functor,
        CVisitSet& VisitSet) const override;

    // CTypeBase interface.
    UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;
    UE_API virtual SmallDefinitionArray FindInstanceMember(const CSymbol& Name, EMemberOrigin Origin, const SQualifier& Qualifier, const CAstPackage* ContextPackage, CVisitSet& VisitSet) const override;
    UE_API virtual EComparability GetComparability() const override;
    UE_API EComparability GetComparability(CVisitSet&) const;
    UE_API bool IsPersistable() const override;
    UE_API virtual void SetRevision(SemanticRevision Revision) override;
    virtual bool CanBeCustomAccessorDataType() const override { return true; }
    virtual bool CanBePredictsVarDataType() const override { return !IsStruct(); }

    // CNominalType interface.
    virtual const CDefinition* Definition() const override { return _Generalized; }

    const CAttributable& GetAttributes() const { return Definition()->CDefinition::GetAttributes(); }
    CAttributable& GetAttributes() { return const_cast<CDefinition*>(Definition())->CDefinition::GetAttributes(); }

    const CAttributable& GetEffectAttributable() const { return _Generalized->_EffectAttributable; }

    bool IsParametric() const
    {
        return !!(IsPositiveType() ? _TypeVariableSubstitutions : _Negative->_TypeVariableSubstitutions).Num();
    }

    bool IsPositiveType() const { return !!_OwnedNegative; }

    const CClass* GetSuperClass() const { return _Superclass; }

    UE_API bool IsPersonaConstructible() const;

    SAccessLevel DerivedConstructorAccessLevel() const
    {
        return _Generalized->_ConstructorAccessLevel.Get(SAccessLevel::EKind::Public);
    }

    // CDefinition interface.
    UE_API void SetAstNode(CExprClassDefinition* AstNode);
    UE_API CExprClassDefinition* GetAstNode() const;

    UE_API void SetIrNode(CExprClassDefinition* AstNode);
    UE_API CExprClassDefinition* GetIrNode(bool bForce = false) const;

    virtual const CLogicalScope* DefinitionAsLogicalScopeNullable() const override { return this; }

    UE_API TArray<TSRef<CExpressionBase>> FindMembersWithPredictsAttribute(bool bIncludeSupers = false) const;

    bool IsPersistenceCompatConstraint() const override { return _bPersistenceCompatConstraint; }

    UE_API void MarkPersistenceCompatConstraint() const;

    bool IsEntitlementCompatConstraint() const override { return _bEntitlementCompatConstraint; }

    UE_API void MarkEntitlementCompatConstraint() const;

    // Instantiate this type at the given polarity.
    UE_API CClass* Instantiate(ETypePolarity Polarity, const TArray<STypeVariableSubstitution>& Substitutions) const;

private:
    mutable TOptional<SInheritanceClosure> _InheritanceClosure;

    // Whether this class's direct super edges (_Superclass/_SuperInterfaces) are final and won't
    // change. Set via SetInheritanceInitialized, which syncs both polarities.
    bool _bInheritanceInitialized{false};

    mutable bool _bPersistenceCompatConstraint{false};
    mutable bool _bEntitlementCompatConstraint{false};
};

class CInstantiatedClass : public CInstantiatedType
{
public:
    CInstantiatedClass(CSemanticProgram& Program, const CClass& Class, ETypePolarity Polarity, TArray<STypeVariableSubstitution> Arguments)
        : CInstantiatedType(Program, Polarity, Move(Arguments))
        , _Class(&Class)
    {
    }

    virtual bool CanBeCustomAccessorDataType() const override { return !_Class->IsInterface(); };

protected:
    UE_API virtual const CNormalType& CreateNormalType() const override;

private:
    const CClass* _Class;
};

}  // namespace uLang

#undef UE_API
