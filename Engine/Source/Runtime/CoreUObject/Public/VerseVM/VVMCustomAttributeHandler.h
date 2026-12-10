// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "VerseVM/VVMVersePropertyMetadata.h"

namespace Verse
{

enum class EAttributeValueType
{
	Logic,
	Int,
	Float,
	Type,
	Class,
	Array,
	String,
};

class CAttributeValue
{
public:
	CAttributeValue(EAttributeValueType InType)
		: Type(InType)
	{
	}

	virtual ~CAttributeValue() = default;

	COREUOBJECT_API virtual FString GetName() const;

	virtual TOptional<FString> ToString() const = 0;

	EAttributeValueType Type;
};

class CAttributeLogicValue : public CAttributeValue
{
public:
	CAttributeLogicValue(bool InValue)
		: CAttributeValue(EAttributeValueType::Logic)
		, Value(InValue)
	{
	}

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	bool Value;
};

class CAttributeIntValue : public CAttributeValue
{
public:
	CAttributeIntValue(int64 InValue)
		: CAttributeValue(EAttributeValueType::Int)
		, Value(InValue)
	{
	}

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	int64 Value;
};

class CAttributeFloatValue : public CAttributeValue
{
public:
	CAttributeFloatValue(double InValue)
		: CAttributeValue(EAttributeValueType::Float)
		, Value(InValue)
	{
	}

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	double Value;
};

class CAttributeTypeValue : public CAttributeValue
{
public:
	CAttributeTypeValue()
		: CAttributeValue(EAttributeValueType::Type)
	{
	}

	COREUOBJECT_API virtual FString GetName() const override;

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	FString TypeName;
	FString FullTypeName;
	TArray<FString> TypeArgs;
};

using CAttributeValueMap = TMap<FName, TSharedPtr<CAttributeValue>>;

class CAttributeClassValue : public CAttributeValue
{
public:
	CAttributeClassValue()
		: CAttributeValue(EAttributeValueType::Class)
	{
	}

	COREUOBJECT_API virtual FString GetName() const override;

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	TSharedPtr<CAttributeTypeValue> ClassType;
	CAttributeValueMap Value;
};

class CAttributeArrayValue : public CAttributeValue
{
public:
	CAttributeArrayValue()
		: CAttributeValue(EAttributeValueType::Array)
	{
	}

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	TArray<TSharedPtr<CAttributeValue>> Value;
};

class CAttributeStringValue : public CAttributeValue
{
public:
	CAttributeStringValue(FString InValue)
		: CAttributeValue(EAttributeValueType::String)
		, Value(InValue)
	{
	}

	COREUOBJECT_API virtual TOptional<FString> ToString() const override;

	FString Value;
};

/**
 * Structure relating to the definition of a class
 */
struct FClassDefinition
{
	FClassDefinition(UStruct* InClass, bool bInIsNative)
		: UeClass(InClass)
		, bIsNative(bInIsNative)
	{
	}

	UStruct* UeClass;

	uint8 bIsNative : 1;
};

/**
 * Structure relating to the definition of a constant
 */
struct FDataDefinition
{
	/** Enumeration that specifies the type of an FDefinition, indicating whether it is safe to static_cast to that type or not */
	enum class EKind
	{
		Constant,
		Variable,
	};

	FDataDefinition(FProperty* InProperty, EKind InKind, bool bInIsAccessibleFromEngineGameplay, bool bInHasNativeRepresentation, FVerseAccessSpecifier InAccessSpecifier)
		: UeProperty(InProperty)
		, Kind(InKind)
		, bIsAccessibleFromEngineGameplay(bInIsAccessibleFromEngineGameplay)
		, bHasNativeRepresentation(bInHasNativeRepresentation)
		, AccessSpecifier(MoveTemp(InAccessSpecifier))
	{
	}

	FProperty* UeProperty;

	/** What kind of data definition is this? */
	EKind Kind;

	uint8 bIsAccessibleFromEngineGameplay : 1;
	uint8 bHasNativeRepresentation : 1;

	/** Verse access specifier declared on this field. */
	FVerseAccessSpecifier AccessSpecifier;
};

/**
 * Structure relating to the definition of a function
 */
struct FFunctionDefinition
{
	FFunctionDefinition(UFunction* InFunction)
		: UeFunction(InFunction)
	{
	}

	UFunction* UeFunction;
};

/**
 * Structure relating to the definition of an enum
 */
struct FEnumDefinition
{
	FEnumDefinition(UEnum* InEnum)
		: UeEnum(InEnum)
	{
	}

	UEnum* UeEnum;
};

/**
 * Interface for native processing of Verse Custom Attributes
 * ----------------------------------------------------------
 * Any Verse attribute that has the attribute @customattribhandler will attempt to call back into native
 * code at UClass construction time, which should be handled by an implementation of this interface.
 *
 * In general, these handlers should be implemented in the native module corresponding to the Verse module
 * that declares the custom attribute. In StartupModule() in that module, the handler should add itself
 * to the AttributeHandlers map, and when UClasses are constructed, any custom attributes with registered
 * names will be processed. When the instance is cleared, the handler is unregistered automatically in the
 * destructor.
 */
class ICustomAttributeHandler
{
public:
	using FClassDefinition = Verse::FClassDefinition;
	using FDataDefinition = Verse::FDataDefinition;
	using FFunctionDefinition = Verse::FFunctionDefinition;
	using FEnumDefinition = Verse::FEnumDefinition;

	COREUOBJECT_API virtual ~ICustomAttributeHandler();

	/** Static helper to search for a handler registered for a given custom attribute name */
	COREUOBJECT_API static ICustomAttributeHandler* FindHandlerForAttribute(const FName AttributeName);

	/**
	 * Handlers to be implemented by each custom attribute, for each type that custom attributes can be applied to.  Returns false if
	 * we were unable to process for the specified name, and implies the linker task will retry again until it succeeds.
	 */
	COREUOBJECT_API virtual bool ProcessAttribute(const CAttributeValue& Payload, const FClassDefinition& Definition, TArray<FString>& OutErrorMessages);
	COREUOBJECT_API virtual bool ProcessAttribute(const CAttributeValue& Payload, const FDataDefinition& Definition, TArray<FString>& OutErrorMessages);
	COREUOBJECT_API virtual bool ProcessAttribute(const CAttributeValue& Payload, const FFunctionDefinition& Definition, TArray<FString>& OutErrorMessages);
	COREUOBJECT_API virtual bool ProcessAttribute(const CAttributeValue& Payload, const FEnumDefinition& Definition, TArray<FString>& OutErrorMessages);

protected:
	/** A static map of the name of the custom attribute, to the handler responsible for processing it */
	COREUOBJECT_API static TMap<FName, ICustomAttributeHandler*> AttributeHandlers;
};

} // namespace Verse