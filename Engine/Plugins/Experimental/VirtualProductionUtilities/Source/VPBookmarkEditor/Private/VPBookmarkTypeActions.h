// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Bookmarks/IBookmarkTypeActions.h"
#include "VPBookmark.h"

class AActor;
class FEditorViewportClient;
class UBookmarkBase;
struct FBookmarkBaseJumpToSettings;

DECLARE_MULTICAST_DELEGATE_OneParam(FVPBookmarkActivated, UVPBookmark*);
DECLARE_MULTICAST_DELEGATE_OneParam(FVPBookmarkDeactivated, UVPBookmark*);

class FVPBookmarkTypeActions : public IBookmarkTypeActions
{
private:
	TWeakObjectPtr<UVPBookmark> LastActiveBookmark;

public:
	FVPBookmarkActivated OnBookmarkActivated;
	FVPBookmarkDeactivated OnBookmarkDeactivated;

private:
	void ActivateBookmark(UVPBookmark* Bookmark, FEditorViewportClient& Client);
	void DeactivateBookmark(UVPBookmark* Bookmark, FEditorViewportClient& Client);

public:
	virtual TSubclassOf<UBookmarkBase> GetBookmarkClass() override;
	virtual void InitFromViewport(UBookmarkBase* InBookmark, FEditorViewportClient& InViewportClient) override;
	virtual void JumpToBookmark(UBookmarkBase* Bookmark, const TSharedPtr<FBookmarkBaseJumpToSettings> InSettings, FEditorViewportClient& InViewportClient) override;

	static AActor* SpawnBookmark(FEditorViewportClient& InViewportClient, const TSubclassOf<AActor> InActorClass, const FVPBookmarkCreationContext& InCreationContext, const FVector& InOffset, const bool bInFlattenRotation);
};