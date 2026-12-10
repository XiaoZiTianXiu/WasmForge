// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"

#define UE_API PERSONA_API

class SAnimNotifyNode;
class SAnimNotifyTrack;


typedef TFunction<TSharedPtr<class SAnimNotifyNode>(struct FAnimNotifyEvent*)> FAnimNotifyNodeFactoryFunction;

//////////////////////////////////////////////////////////////////////////
// SAnimNotifyNode

struct FAnimNotifyNodeFactory 
{
public:
	/** Allow others to register custom node types for custom notifies. */
	UE_API static FDelegateHandle RegisterFactory(FAnimNotifyNodeFactoryFunction InFactory);

	/** Unregister the Factory */
	UE_API static void UnregisterFactory(FDelegateHandle InHandle);

	/** Get registered factories. */
	UE_API static const TArray<FAnimNotifyNodeFactoryFunction>& GetRegisteredFactories() { return RegisteredFactories; }

private:

	static TArray<FAnimNotifyNodeFactoryFunction> RegisteredFactories;
	static TArray<FDelegateHandle> RegisteredFactoryHandles;
};

#undef UE_API