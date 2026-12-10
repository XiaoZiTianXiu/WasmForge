// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Interfaces/OnlineTurnBasedInterface.h"

@class FTurnBasedMatchmakerDelegateIOS;
@class GKMatchRequest;
@class GKTurnBasedMatchmakerViewController;

class FTurnBasedMatchmakerIOS : public FTurnBasedMatchmakerDelegate
{
public:
    FTurnBasedMatchmakerIOS(FTurnBasedMatchmakerDelegate& _Delegate);
    ~FTurnBasedMatchmakerIOS();

    void ShowWithMatchRequest(const FTurnBasedMatchRequest& Request);

    virtual void OnMatchmakerCancelled() override;
    virtual void OnMatchmakerFailed() override;
    virtual void OnMatchFound(FTurnBasedMatchRef Match) override;

private:
    GKMatchRequest* GetGKMatchRequestFromMPMatchRequest(const FTurnBasedMatchRequest& Request) const;
    void DismissMatchmaker();

    FTurnBasedMatchRequest MatchRequest;

    GKTurnBasedMatchmakerViewController* MatchmakerViewController;
    FTurnBasedMatchmakerDelegateIOS* IOSDelegate;
    FTurnBasedMatchmakerDelegate* Delegate;
};
