// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "SocialInteractionMacros.h"
#include "User/SocialUser.h"

/**
* Default Party interactions supported by the Social framework
*/

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, InviteToParty);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, JoinParty);

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, RequestToJoinParty);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, AcceptJoinRequest);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, DismissJoinRequest);

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, AcceptPartyInvite);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, RejectPartyInvite);

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, LeaveParty);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, KickPartyMember);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, PromoteToPartyLeader);
