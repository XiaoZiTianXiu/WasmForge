// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/** 
Base class for objects in TLS that support auto-cleanup. 
Polymorphically deletes registered instances on thread exit.
*/
class FTlsAutoCleanup
{
public:
	/** Virtual destructor. */
	virtual ~FTlsAutoCleanup() = default;

	/** Register this instance to be auto-cleanup. */
	CORE_API void Register();
};

/** Wrapper for values to be stored in TLS that support auto-cleanup. */
template< class T >
class TTlsAutoCleanupValue
	: public FTlsAutoCleanup
{
public:

	/** Constructor. */
	TTlsAutoCleanupValue(const T& InValue)
		: Value(InValue)
	{ }

	/** Constructor. */
	TTlsAutoCleanupValue(T&& InValue)
		: Value(MoveTemp(InValue))
	{ }

	/** Gets the value. */
	T Get() const
	{
		return Value;
	}

	/** Gets the value. */
	T& Get()
	{
		return Value;
	}

	/* Sets the value. */
	void Set(const T& InValue)
	{
		Value = InValue;
	}

	/* Sets the value. */
	void Set(T&& InValue)
	{
		Value = MoveTemp(InValue);
	}

private:

	/** The value. */
	T Value;
};
