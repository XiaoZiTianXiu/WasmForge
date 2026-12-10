// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

class FProperty;
class UFunction;
class UObject;
struct FOutParmRec;

namespace UE::Net::Private
{
	/**
	 * RAII guard that destroys an out-parameter value when it goes out of scope.
	 * Used by CopyOutParametersToLocalParameters to ensure copied out-param values
	 * are properly cleaned up.
	 */
	struct FAutoDestructProperty
	{
		FProperty* Property = nullptr;
		void* LocalParameters = nullptr;

		FAutoDestructProperty(FProperty* InProp, void* InLocalParams);
		FAutoDestructProperty(FAutoDestructProperty&& rhs);
		~FAutoDestructProperty();

		FAutoDestructProperty(const FAutoDestructProperty&) = delete;
		FAutoDestructProperty& operator=(const FAutoDestructProperty&) = delete;
	};

	/**
	 * Copies out-parameters from an RPC's OutParms chain into the local parameter block.
	 * Returns an array of FAutoDestructProperty guards that will clean up the copies when
	 * they go out of scope.
	 *
	 * This must be called by any net driver that reads RPC parameters, to ensure the
	 * parameters remain valid even if another driver destroys the originals first.
	 */
	TArray<FAutoDestructProperty> CopyOutParametersToLocalParameters(UFunction* Function, FOutParmRec* OutParms, void* LocalParms, UObject* TargetObj);

} // namespace UE::Net::Private
