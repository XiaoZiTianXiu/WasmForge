// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FArchive;
class UObject;

namespace SerializeObjectState
{
	/**
	 * Serializes the object and all its subobjects.
	 */
	void SerializeWithSubobjects(FArchive& Archive, UObject* Root);
}


