// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetAsyncFunctionResultJsonConverter.h"

#include "Misc/AssertionMacros.h"

#include "ToolsetRegistry/ToolsetJson.h"

TSharedRef<FJsonObject>
UE::ToolsetRegistry::Internal::FToolsetAsyncFunctionResultJsonConverter::PropertyToJsonSchema(
	TNotNull<const FProperty*> Property) const
{
	TSharedPtr<FJsonObject> Schema = ToolsetJson::PropertyToJsonSchema(Property);
	check(Schema.IsValid());
	return Schema.ToSharedRef();
}

TSharedPtr<FJsonValue>
UE::ToolsetRegistry::Internal::FToolsetAsyncFunctionResultJsonConverter::PropertyToJsonData(
	TNotNull<FProperty*> Property, TNotNull<const void*> Value) const
{
	return ToolsetJson::PropertyToJsonData(Property, Value);
}
