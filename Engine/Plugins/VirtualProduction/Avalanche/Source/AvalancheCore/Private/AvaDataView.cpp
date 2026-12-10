// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaDataView.h"

namespace UE::Ava
{

FDataView::FDataView(const UStruct* InStruct, void* InMemory)
	: Struct(InStruct)
	, Memory(InMemory)
{
	// Avoid cases where a non-null memory is provided with a null struct.
	check(!Memory || (Memory && Struct));
}

FDataView::FDataView(UObject* Object)
	: FDataView(Object ? Object->GetClass() : nullptr, Object)
{
}

bool FDataView::IsValid() const
{
	return Memory && Struct;
}

bool FDataView::IsValidFor(const UStruct* InStruct) const
{
	return IsValid() && Struct->IsChildOf(InStruct);
}

FConstDataView::FConstDataView(const UStruct* InStruct, const void* InMemory)
	: Struct(InStruct)
	, Memory(InMemory)
{
	// Avoid cases where a non-null memory is provided with a null struct.
	check(!Memory || (Memory && Struct));
}

FConstDataView::FConstDataView(const UObject* Object)
	: FConstDataView(Object ? Object->GetClass() : nullptr, Object)
{
}

bool FConstDataView::IsValid() const
{
	return Memory && Struct;
}

bool FConstDataView::IsValidFor(const UStruct* InStruct) const
{
	return IsValid() && Struct->IsChildOf(InStruct);
}

} // UE::Ava
