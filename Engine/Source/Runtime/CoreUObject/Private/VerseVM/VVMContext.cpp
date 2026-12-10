// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
#include "VerseVM/VVMContext.h"
#include "AutoRTFM.h"
#include "VerseVM/VVMCVars.h"
#include "VerseVM/VVMContentScope.h"
#include "VerseVM/VVMFailureContext.h"
#include "VerseVM/VVMLog.h"
#include "VerseVM/VVMRuntimeError.h"
#include "VerseVM/VVMStoppedWorld.h"

namespace Verse
{

void FIOContext::DieIfInvariantsBroken() const
{
	V_DIE_UNLESS(GetImpl()->IsLive());
	V_DIE_IF(GetImpl()->HasAccess());
}

void FIOContext::PairHandshake(FContext Context, TFunctionRef<void(FHandshakeContext)> HandshakeAction) const
{
	DieIfInvariantsBroken();
	GetImpl()->PairHandshake(Context.GetImpl(), HandshakeAction);
	DieIfInvariantsBroken();
}

void FIOContext::SoftHandshake(TFunctionRef<void(FHandshakeContext)> HandshakeAction) const
{
	DieIfInvariantsBroken();
	GetImpl()->SoftHandshake(HandshakeAction);
	DieIfInvariantsBroken();
}

// This is the unstructured STW API. It lets you control how you resume threads.
FStoppedWorld FIOContext::StopTheWorld() const
{
	DieIfInvariantsBroken();
	return GetImpl()->StopTheWorld();
}

// This is the structured STW API.
void FIOContext::HardHandshake(TFunctionRef<void(FHardHandshakeContext)> HandshakeAction) const
{
	DieIfInvariantsBroken();
	GetImpl()->HardHandshake(HandshakeAction);
	DieIfInvariantsBroken();
}

FStopRequest FHandshakeContext::RequestStop() const
{
	GetImpl()->RequestStop();
	return FStopRequest(*this);
}
} // namespace Verse
#endif // WITH_VERSE_VM || defined(__INTELLISENSE__)