// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/**
 * Data types for columns in an SQLite table.
 */
enum class ESQLiteColumnType : uint8
{
	/** 64-bit signed integer */
	Integer,

	/** 64-bit IEEE floating point number */
	Float,

	/** String */
	String,

	/** BLOB */
	Blob,

	/** NULL */
	Null,
};
