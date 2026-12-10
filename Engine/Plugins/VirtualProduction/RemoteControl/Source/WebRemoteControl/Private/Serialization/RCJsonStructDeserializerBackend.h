// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Backends/JsonStructDeserializerBackend.h"

/**
 * Implements a custom reader for UStruct serialization using Json.
 * Tries to read enum values using the display name.
 */
class FRCJsonStructDeserializerBackend
	: public FJsonStructDeserializerBackend
{
public:

	/**
	 * Initialize the deserializer
	 * @param InArchive The archive to deserialize from.
	 */
	FRCJsonStructDeserializerBackend(FArchive& InArchive)
		: FJsonStructDeserializerBackend(InArchive)
	{ }


	// IStructDeserializerBackend interface
	virtual bool ReadProperty(FProperty* Property, FProperty* Outer, void* Data, int32 ArrayIndex) override;
};
