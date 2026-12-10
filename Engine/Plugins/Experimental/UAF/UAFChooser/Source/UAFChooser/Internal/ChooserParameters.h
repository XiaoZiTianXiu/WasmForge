// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "IChooserParameterBool.h"
#include "IChooserParameterFloat.h"
#include "IChooserParameterEnum.h"
#include "ChooserParameterName.h"
#include "IChooserParameterRandomize.h"
#include "IChooserParameterObject.h"
#include "IChooserParameterGameplayTag.h"
#include "IChooserParameterProxyTable.h"
#include "IChooserParameterStruct.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Variables/AnimNextVariableReference.h"
#include "ChooserParameters.generated.h"

USTRUCT(DisplayName = "Bool Anim Param")
struct FBoolAnimProperty :  public FChooserParameterBoolBase
{
	GENERATED_BODY()
public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FName VariableName_DEPRECATED;

	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableBool Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, bool& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, bool InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;

#if WITH_EDITORONLY_DATA
	bool Serialize(FArchive& Ar);
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FBoolAnimProperty> : public TStructOpsTypeTraitsBase2<FBoolAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Object Anim Param")
struct FObjectAnimProperty :  public FChooserParameterObjectBase
{
	GENERATED_BODY()
public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableObject Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, FSoftObjectPath& OutResult) const override;
	virtual bool GetValue(FChooserEvaluationContext& Context, UObject*& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, const FSoftObjectPath& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, UObject* OutResult) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;
	virtual void PostLoad() override;

#if WITH_EDITOR
	virtual UClass* GetAllowedClass() const;
#endif

#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FObjectAnimProperty> : public TStructOpsTypeTraitsBase2<FObjectAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Float Anim Param")
struct FFloatAnimProperty :  public FChooserParameterFloatBase
{
	GENERATED_BODY()
public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FName VariableName_DEPRECATED;

	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableDouble Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, double& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, double InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;

#if WITH_EDITORONLY_DATA
	bool Serialize(FArchive& Ar);
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FFloatAnimProperty> : public TStructOpsTypeTraitsBase2<FFloatAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Enum Anim Param")
struct FEnumAnimProperty :  public FChooserParameterEnumBase
{
	GENERATED_BODY()

public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FName VariableName_DEPRECATED;

	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableEnum Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, uint8& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, uint8 InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;
	virtual void PostLoad() override;

#if WITH_EDITORONLY_DATA
	bool Serialize(FArchive& Ar);
	void PostSerialize(const FArchive& Ar);
#endif

#if WITH_EDITOR
	virtual const UEnum* GetEnum() const override;
#endif
};

template<>
struct TStructOpsTypeTraits<FEnumAnimProperty> : public TStructOpsTypeTraitsBase2<FEnumAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Name Anim Param")
struct FNameAnimProperty :  public FChooserParameterNameBase
{
	GENERATED_BODY()
public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableName Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, FName& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, const FName& InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;

#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FNameAnimProperty> : public TStructOpsTypeTraitsBase2<FNameAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Randomize Context Anim Param")
struct FRandomizeAnimProperty : public FChooserParameterRandomizeBase
{
	GENERATED_BODY()
public:

	FRandomizeAnimProperty();

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	// The randomization context is state the chooser updates in place, so this only resolves when
	// bound to a variable or a struct member of one.  The constant value is never used.
	UPROPERTY(DisplayName = "Value", EditAnywhere, Category = "Value")
	FBindableStruct Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, FChooserRandomizationContext*& OutResult) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;

#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FRandomizeAnimProperty> : public TStructOpsTypeTraitsBase2<FRandomizeAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Struct Anim Param")
struct FStructAnimProperty : public FChooserParameterStructBase
{
	GENERATED_BODY()
public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	// Deliberately unfiltered: any struct type is bindable, and the bound destination's type is
	// what gives the owning column its row value type via GetStructType.
	UPROPERTY(DisplayName = "Output", EditAnywhere, Category="Output")
	FBindableOutputStruct Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, const FInstancedStruct& InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;

#if WITH_EDITOR
	virtual UScriptStruct* GetStructType() const override;
#endif

#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FStructAnimProperty> : public TStructOpsTypeTraitsBase2<FStructAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Proxy Table Anim Param")
struct FProxyTableAnimProperty : public FChooserParameterProxyTableBase
{
	GENERATED_BODY()
public:

	FProxyTableAnimProperty();

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FAnimNextVariableReference Variable_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableObject Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, const UProxyTable*& OutResult) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;

#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
};

template<>
struct TStructOpsTypeTraits<FProxyTableAnimProperty> : public TStructOpsTypeTraitsBase2<FProxyTableAnimProperty>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
	};
#endif
};

USTRUCT(DisplayName = "Gameplay Tag Anim Param")
struct FGameplayTagAnimProperty : public FChooserParameterGameplayTagBase
{
	GENERATED_BODY()
public:

	FGameplayTagAnimProperty();

	UPROPERTY(DisplayName = "Value", EditAnywhere, Category="Value")
	FBindableStruct Value;

	virtual bool GetValue(FChooserEvaluationContext& Context, FGameplayTagContainer& OutResult) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, const FGameplayTagContainer& InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;
};

USTRUCT(DisplayName = "Gameplay Tag Query Anim Param")
struct FGameplayTagQueryAnimProperty : public FChooserParameterGameplayTagQueryBase
{
	GENERATED_BODY()
public:

	FGameplayTagQueryAnimProperty();

	UPROPERTY(DisplayName = "Output", EditAnywhere, Category="Output")
	FBindableOutputStruct Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, const FGameplayTagQuery& InValue) const override;

	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual void AddSearchNames(FStringBuilderBase& Builder) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
};
