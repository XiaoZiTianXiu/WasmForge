// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VerseVM/VVMCustomAttributeHandler.h"

namespace Verse
{

FString CAttributeValue::GetName() const
{
	checkf(false, TEXT("Attempt to get attribute value name from a type that doesn't support it"));
	return {};
}

TOptional<FString> CAttributeLogicValue::ToString() const
{
	return FString(Value ? "true" : "false");
}

TOptional<FString> CAttributeIntValue::ToString() const
{
	return FString::Printf(TEXT("%lld"), Value);
}

TOptional<FString> CAttributeFloatValue::ToString() const
{
	return FString::Printf(TEXT("%lf"), Value);
}

FString CAttributeTypeValue::GetName() const
{
	return TypeName;
}

TOptional<FString> CAttributeTypeValue::ToString() const
{
	return {};
}

FString CAttributeClassValue::GetName() const
{
	return ClassType->TypeName;
}

TOptional<FString> CAttributeClassValue::ToString() const
{
	// These attributes should have at most one field, which is a string.
	if (Value.Num() != 1)
	{
		return {};
	}

	const CAttributeValueMap::ElementType& Pair = *Value.begin();
	if (Pair.Value->Type != EAttributeValueType::String)
	{
		return {};
	}
	return static_cast<CAttributeStringValue&>(*Pair.Value).Value;
}

TOptional<FString> CAttributeArrayValue::ToString() const
{
	return {};
}

TOptional<FString> CAttributeStringValue::ToString() const
{
	return Value;
}

TMap<FName, ICustomAttributeHandler*> ICustomAttributeHandler::AttributeHandlers;

ICustomAttributeHandler::~ICustomAttributeHandler()
{
	TArray<FName> KeysToRemove;

	// Can't modify a TMap while iterating, so save off the keys that we handle...
	for (auto& MapIt : AttributeHandlers)
	{
		if (MapIt.Value == this)
		{
			KeysToRemove.Add(MapIt.Key);
		}
	}

	// ...and then remove them after
	for (FName KeyIt : KeysToRemove)
	{
		AttributeHandlers.Remove(KeyIt);
	}
}

ICustomAttributeHandler* ICustomAttributeHandler::FindHandlerForAttribute(const FName AttributeName)
{
	ICustomAttributeHandler** Handler = AttributeHandlers.Find(AttributeName);
	if (Handler)
	{
		return *Handler;
	}

	return nullptr;
}

bool ICustomAttributeHandler::ProcessAttribute(const CAttributeValue& Payload, const FClassDefinition& Definition, TArray<FString>& OutErrorMessages)
{
	OutErrorMessages.Add(TEXT("ProcessAttribute is unimplemented"));
	return false;
}

bool ICustomAttributeHandler::ProcessAttribute(const CAttributeValue& Payload, const FDataDefinition& Definition, TArray<FString>& OutErrorMessages)
{
	OutErrorMessages.Add(TEXT("ProcessAttribute is unimplemented"));
	return false;
}

bool ICustomAttributeHandler::ProcessAttribute(const CAttributeValue& Payload, const FFunctionDefinition& Definition, TArray<FString>& OutErrorMessages)
{
	OutErrorMessages.Add(TEXT("ProcessAttribute is unimplemented"));
	return false;
}

bool ICustomAttributeHandler::ProcessAttribute(const CAttributeValue& Payload, const FEnumDefinition& Definition, TArray<FString>& OutErrorMessages)
{
	OutErrorMessages.Add(TEXT("ProcessAttribute is unimplemented"));
	return false;
}

} // namespace Verse