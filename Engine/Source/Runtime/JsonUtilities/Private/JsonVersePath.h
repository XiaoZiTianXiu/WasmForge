// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FJsonObject;
class UScriptStruct;

/**
 * UE::Core::FVersePath as a JSON string: FJsonObjectConverter reads and writes it through its text import and export,
 * so its schema is a string rather than an object of its reflected fields.
 */
namespace UE::Json::Private
{
	/** @return True if InStruct is UE::Core::FVersePath. */
	bool IsVersePathStruct(const UScriptStruct* InStruct);

	/**
	 * Fills the JSON schema of a Verse path: a string whose pattern is the Verse path content grammar, or an empty
	 * string for a Verse path that holds no path.
	 */
	void MakeVersePathSchema(const TSharedRef<FJsonObject>& OutSchema);
}
