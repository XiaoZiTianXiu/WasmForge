// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/Core/Misc/NetContext.h"
#include "Misc/AssertionMacros.h"

namespace UE::Net
{

bool FNetContext::bIsInRPCStack = false;

FScopedNetContextRPC::FScopedNetContextRPC()
{
	FNetContext::bIsInRPCStack = true;
}

FScopedNetContextRPC::~FScopedNetContextRPC()
{
	checkSlow(FNetContext::bIsInRPCStack); // Cannot have two remote rpc stacked on top of each other
	FNetContext::bIsInRPCStack = false;
}

} // end namespace UE::Net

