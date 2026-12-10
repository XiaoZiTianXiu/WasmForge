// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"
#include "CurveEditorKeyProxy.generated.h"

/** Scalar read and write access to a key proxy's value. Get and Set reference the proxy, so the accessor must not outlive the proxy. */
struct FKeyValueScalarAccessor
{
	/** Returns the key's current value as a double. */
	TFunction<double()> Get;

	/**
	 * Writes a scalar to the proxy's value, downcasting to its concrete type.
	 *
	 * Call PreEditChange before Set and PostEditChange after it. PostEditChange writes the proxy's value to the key, and without it the next UpdateValuesFromRawData overwrites the proxy's value.
	 */
	TFunction<void(double)> Set;

	explicit operator bool() const
	{
		return static_cast<bool>(Get) && static_cast<bool>(Set);
	}
};

UINTERFACE(MinimalAPI)
class UCurveEditorKeyProxy : public UInterface
{
	GENERATED_BODY()
};

/**
 * Interface that can be implemented by any object passed to a curve editor to use as a key editing proxy.
 * When used, UpdateValuesFromRawData will be called every frame to optionally retrieve the current values
 * of the key for this proxy.
 */
class ICurveEditorKeyProxy
{
public:

	GENERATED_BODY()

	/**
	 * Called by the curve editor to update this instance's properties with the underlying raw data, if necessary
	 */
	virtual void UpdateValuesFromRawData() = 0;

	/** 
	 * Allows to expose a scalar read/write access to a key proxy's value. Useful to allow scalar editing when 
	 * keys of different scalar types (double, float, int keys) are selected.
	 */
	virtual FKeyValueScalarAccessor GetKeyValueAccessor()
	{
		return FKeyValueScalarAccessor();
	}
};
