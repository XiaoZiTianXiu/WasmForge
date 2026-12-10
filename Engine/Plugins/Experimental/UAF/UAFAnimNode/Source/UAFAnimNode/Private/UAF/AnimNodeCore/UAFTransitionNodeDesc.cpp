// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFTransitionDesc)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFTransitionDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const
	{
		// A subclass must implement this function. Reaching this code is an error in the program.
		ensureMsgf(false, TEXT("FUAFTransitionDesc CreateInstance Unimplemented!!"));

		// CreateInstance should never return a null pointer, instead we return the target node directly.
		// This is equivalent to a transition with a zero duration.
		return Target;
	}

	namespace Private
	{
		// The one default transition. MakeDefaultTransitionDesc and GetDefaultTransitionDesc both read it, and
		// thus they always agree. A new Simple Transition already uses DefaultTransitionDuration and
		// DefaultTransitionBlendOption.
		//
		// The first call makes the object, after the reflection system starts. The object holds no binding and
		// no reference to a UObject that the garbage collector can destroy.
		static const FUAFSimpleTransitionDesc& GetDefaultSimpleTransitionDesc()
		{
			static const FUAFSimpleTransitionDesc DefaultDesc;
			return DefaultDesc;
		}
	}

	TInstancedStruct<FUAFTransitionDesc> MakeDefaultTransitionDesc()
	{
		// Give the type as a template argument. Make(TArgs&&...) otherwise uses the base structure as its
		// type, and it removes the members of the derived structure.
		return TInstancedStruct<FUAFTransitionDesc>::Make<FUAFSimpleTransitionDesc>(Private::GetDefaultSimpleTransitionDesc());
	}

	const FUAFTransitionDesc& GetDefaultTransitionDesc()
	{
		return Private::GetDefaultSimpleTransitionDesc();
	}
}
