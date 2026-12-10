// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "SocialInteractionMacros.h"
#include "User/SocialUser.h"

/**
 * Core set of user/friend interactions supported by the Social framework
 */

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, AddFriend);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, AddPlatformFriend);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, RemoveFriend);

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, AcceptFriendInvite);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, RejectFriendInvite);

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, Block);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, Unblock);
DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, PrivateMessage);

DECLARE_SOCIAL_INTERACTION_EXPORT(PARTY_API, ShowPlatformProfile);
