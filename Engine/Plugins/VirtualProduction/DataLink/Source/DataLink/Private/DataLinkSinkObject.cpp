// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkSinkObject.h"
#include "DataLinkSink.h"

UDataLinkSinkObject::UDataLinkSinkObject()
{
	Sink = MakeShared<FDataLinkSink>();
}

void UDataLinkSinkObject::ResetSink()
{
	Sink = MakeShared<FDataLinkSink>();
}

TSharedPtr<FDataLinkSink> UDataLinkSinkObject::GetSink() const
{
	return Sink;
}

const UDataLinkSinkObject* UDataLinkSinkObject::GetSinkObject_Implementation() const
{
	return this;
}
