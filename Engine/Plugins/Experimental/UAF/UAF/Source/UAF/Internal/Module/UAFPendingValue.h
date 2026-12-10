// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Misc/ScopeLock.h"
#include "Misc/TransactionallySafeCriticalSection.h"

namespace UE::UAF
{

// Holds the latest value written from any thread until a single reader consumes it.
// Writes between reads replace each other. The last value is kept so it can be made pending again.
template<typename ValueType>
class TPendingValue
{
public:
	// Replace any unconsumed value
	void Set(const ValueType& InValue)
	{
		UE::TScopeLock Lock(Mutex);
		Value = InValue;
		bPending = true;
		bHasValue = true;
	}

	// Returns the value written since the last consume, if any
	TOptional<ValueType> Consume()
	{
		UE::TScopeLock Lock(Mutex);
		if (!bPending)
		{
			return TOptional<ValueType>();
		}
		bPending = false;
		return Value;
	}

	// Make the last written value pending again. Does nothing if no value was ever written.
	void Repeat()
	{
		UE::TScopeLock Lock(Mutex);
		bPending = bHasValue;
	}

private:
	FTransactionallySafeCriticalSection Mutex;
	ValueType Value = ValueType();
	bool bPending = false;
	bool bHasValue = false;
};

} // namespace UE::UAF
