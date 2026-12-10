// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Regression coverage for the ServerMutePlayer null-id vulnerability (VLN-10368 / HackerOne #3740574)
//
// A connected client can crash a dedicated server with a single ServerMutePlayer RPC whose
// FUniqueNetIdRepl argument is V2 encoded. The wrapper is IsValid() == true (so the
// UFUNCTION(server, reliable, WithValidation) gate, which only checks PlayerId.IsValid(), passes)
// while it is not a V1 id, so it has no V1 net id. Before the fix the server path resolved that id
// with MuteId.GetUniqueNetId() (firing a non-fatal ensure(IsV1()) in Development) and fed the
// resulting null pointer to VoicePacketFilterMap.FindOrAdd(PlayerId.ToSharedRef()), crashing the
// server (check() in Development, raw null dereference in Shipping where check() is compiled out).
//
// The fix rejects a non-V1 id in FPlayerMuteList::ServerMute/Unmute/Block/UnblockPlayer before
// GetUniqueNetId() is ever called, with AddVoiceBlockReason/RemoveVoiceBlockReason guarding the
// sink as defense in depth.

#include "Misc/AutomationTest.h"
#include "Online/CoreOnline.h"
#include "GameFramework/OnlineReplStructs.h"
#include "GameFramework/PlayerMuteList.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MuteListSecurityTest
{
	// Build the dangerous wrapper an attacker delivers: a V2 (FAccountId) FUniqueNetIdRepl whose
	// IsValid() is true but which is not V1, so it has no V1 net id.
	//
	// EOnlineServices::GameDefined_3 has no registered IOnlineAccountIdRegistry in a bare editor, so
	// FOnlineIdRegistryRegistry::ToAccountId falls through to FOnlineForeignAccountIdRegistry, which
	// mints a non-zero (therefore valid) FAccountId from any non-empty byte array. This is the same
	// resolution FromReplicationData performs on the attacker-controlled OnlineServices value and
	// ReplicationData blob.
	static FUniqueNetIdRepl MakeCraftedV2UniqueNetId()
	{
		const TArray<uint8> CraftedRepData = { 0xDE, 0xAD, 0xBE, 0xEF };
		const UE::Online::FAccountId ForeignAccountId =
			UE::Online::FOnlineIdRegistryRegistry::Get().ToAccountId(UE::Online::EOnlineServices::GameDefined_3, CraftedRepData);

		FUniqueNetIdRepl CraftedId;
		CraftedId.SetAccountId(ForeignAccountId);
		return CraftedId;
	}
}

// Proves the validate-gate-vs-sink contradiction the vulnerability rests on: a crafted V2 id is
// IsValid() == true, so Server*Player_Validate (which only checks PlayerId.IsValid()) accepts it,
// yet it is not a V1 id, so the mute sink would be handed a null V1 net id. Delivery over the wire
// is covered by the live HackerOne repro and FOnlineForeignAccountIdRegistry::FromReplicationData.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUniqueNetIdReplV2ValidateSinkMismatchTest, "System.Engine.Online.UniqueNetIdRepl.V2 Validate Sink Mismatch", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FUniqueNetIdReplV2ValidateSinkMismatchTest::RunTest(const FString& Parameters)
{
	FUniqueNetIdRepl CraftedId = MuteListSecurityTest::MakeCraftedV2UniqueNetId();
	if (!TestTrue(TEXT("Foreign registry produced a valid V2 account id to craft the payload from"), CraftedId.IsValid() && CraftedId.IsV2()))
	{
		return false;
	}

	// The validation gate (Server*Player_Validate) only inspects IsValid(), which this V2 id passes.
	TestTrue(TEXT("Validate gate (PlayerId.IsValid()) accepts the crafted V2 id"), CraftedId.IsValid());

	// ...but it is not a V1 id, so the mute sink would be handed a null V1 net id.
	TestFalse(TEXT("Crafted V2 id is not V1, so it has no V1 net id for the sink"), CraftedId.IsV1());

	return true;
}

// Drives the real RPC entry points with a crafted V2 id and proves they reject it without crashing.
// Pre-fix each resolves the id with GetUniqueNetId() -> null and crashes at the mute sink (and fires
// ensure(IsV1()) in Development first). Post-fix each rejects the non-V1 id up front, before
// GetUniqueNetId() is called, so no ensure fires and the server stays up. A rejected id is dropped
// before OwningPC is dereferenced, so a null controller is safe here.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerMuteListServerMuteV2NullDerefTest, "System.Engine.Online.PlayerMuteList.ServerMutePlayer V2 NullDeref", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FPlayerMuteListServerMuteV2NullDerefTest::RunTest(const FString& Parameters)
{
	FUniqueNetIdRepl CraftedId = MuteListSecurityTest::MakeCraftedV2UniqueNetId();
	if (!TestTrue(TEXT("Crafted id is a valid V2 (FAccountId) wrapper"), CraftedId.IsValid() && CraftedId.IsV2()))
	{
		return false;
	}
	if (!TestFalse(TEXT("Crafted V2 id is not V1, so it has no V1 net id (the input the fix must reject)"), CraftedId.IsV1()))
	{
		return false;
	}

	// The four client-facing mute/block RPC entry points plus the gameplay mute paths, which share the
	// same sink. Pre-fix each crashes on the crafted V2 id; reaching the line past them means the fix
	// rejected the id without crashing. (Absence of the GetV1() ensure is shown by the pre-fix vs
	// post-fix build comparison, not asserted here: ensure() fires once per call site, so it cannot be
	// reliably re-observed within a single process.)
	// Every call below takes the rejection path, which logs a throttled LogNet Warning. Declare it as
	// expected so it is not elevated to a test error (bElevateLogWarningsToErrors defaults to true).
	// Occurrences = 0 accepts any count, since the 5s throttle may suppress it entirely.
	AddExpectedMessagePlain(TEXT("ignored a unique id with no usable V1 net id"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	FPlayerMuteList MuteList;
	MuteList.ServerMutePlayer(nullptr, CraftedId);
	MuteList.ServerUnmutePlayer(nullptr, CraftedId);
	MuteList.ServerBlockPlayer(nullptr, CraftedId);
	MuteList.ServerUnblockPlayer(nullptr, CraftedId);
	MuteList.GameplayMutePlayer(nullptr, CraftedId);
	MuteList.GameplayUnmutePlayer(nullptr, CraftedId);
	AddInfo(TEXT("All mute/block/gameplay entry points rejected the V2 id without crashing"));

	// The crafted V2 id must not have registered a block reason for anyone.
	TestEqual(TEXT("No block reason registered for the crafted V2 id"), MuteList.VoicePacketFilterMap.Num(), 0);

	// Defense in depth: the sink helpers also reject a raw null id directly.
	TestFalse(TEXT("AddVoiceBlockReason rejects a null id"), MuteList.AddVoiceBlockReason(nullptr, EVoiceBlockReasons::Muted));
	TestFalse(TEXT("RemoveVoiceBlockReason reports nothing removed for a null id"), MuteList.RemoveVoiceBlockReason(nullptr, EVoiceBlockReasons::Muted));

	return true;
}

#endif //WITH_DEV_AUTOMATION_TESTS
