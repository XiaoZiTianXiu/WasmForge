// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Bookmarks/BookmarkScoped.h"

#include "Bookmarks/BookmarkSingleViewportActions.h"

FBookmarkScoped::FBookmarkScoped() :
	Actions(MakeShared<FBookmarkSingleViewportActions>())
{
	// Bookmark all viewports to restore when going out of scope
	for (FEditorViewportClient* ViewportClient : GEditor->GetAllViewportClients())
	{
		UBookMark* BookMark = NewObject<UBookMark>();
		BookMark->AddToRoot();
		Actions->InitFromViewport(BookMark, *ViewportClient);
		BookMarks.Add(ViewportClient, BookMark);
	}
}


FBookmarkScoped::~FBookmarkScoped()
{
	// Restore all viewport bookmarks
	for (FEditorViewportClient* ViewportClient : GEditor->GetAllViewportClients())
	{
		if (UBookMark** BookMark = BookMarks.Find(ViewportClient))
		{
			TSharedPtr<FBookmarkBaseJumpToSettings> Settings = MakeShared<FBookmarkJumpToSettings>();
			Actions->JumpToBookmark(*BookMark, Settings, *ViewportClient);
		}
	}

	for (TPair<FEditorViewportClient*, UBookMark*>& Pair : BookMarks)
	{
		Pair.Value->RemoveFromRoot();
	}
}
