// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldBookmark/WorldBookmarkFactory.h"
#include "WorldBookmark/WorldBookmark.h"
#include "Misc/AssertionMacros.h"
#include "Templates/SubclassOf.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldBookmarkFactory)


UWorldBookmarkFactory::UWorldBookmarkFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UWorldBookmark::StaticClass();

	bCreateNew = true;
	bEditAfterNew = true;
	bEditorImport = false;
}

UObject* UWorldBookmarkFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UWorldBookmark* Bookmark = NewObject<UWorldBookmark>(InParent, Name, Flags);
	check(Bookmark);
	return Bookmark;
}
