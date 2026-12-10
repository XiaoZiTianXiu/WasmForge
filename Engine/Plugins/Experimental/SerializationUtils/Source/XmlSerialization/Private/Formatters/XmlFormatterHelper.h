// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

class FProperty;
class FStructuredArchiveRecord;
class UObject;

namespace UE::XmlSerialization::Private::FormatterHelper
{
	void SerializeObject(FStructuredArchiveRecord& InRootRecord, UObject* InObject
		, const TFunction<bool(FProperty*)>& ShouldSkipProperty = TFunction<bool(FProperty*)>());
}