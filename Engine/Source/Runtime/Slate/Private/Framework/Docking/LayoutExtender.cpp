// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Docking/LayoutExtender.h"

void FLayoutExtender::ExtendLayout(FTabId PredicateTabId, ELayoutExtensionPosition Position, FTabManager::FTab TabToAdd)
{
	TabExtensions.Add(PredicateTabId, FExtendedTab(Position, TabToAdd));
}

void FLayoutExtender::ExtendSplitter(FTabId PredicateTabId, ESplitterExtensionOrientation SplitterOrientation, const FSplitterExtension& SplitterExtension)
{
	SplitterCallbackExtensions.Add({ PredicateTabId, SplitterOrientation }, FExtendedSplitter(SplitterExtension));
}

void FLayoutExtender::ExtendArea(FName ExtensionId, const FAreaExtension& AreaExtension)
{
	AreaExtensions.Add(ExtensionId, FExtendedArea(AreaExtension));
}

void FLayoutExtender::ExtendStack(FName ExtensionId, ELayoutExtensionPosition Position, FTabManager::FTab TabToAdd, bool bShouldBeForegrounded)
{
	StackExtensions.Add(ExtensionId, FExtendedTab(Position, TabToAdd, bShouldBeForegrounded));
}

void FLayoutExtender::ExtendAreaRecursive(const TSharedRef<FTabManager::FArea>& Area) const
{
	FName ExtensionId = Area->GetExtensionId();
	if (ExtensionId == NAME_None)
	{
		return;
	}

	for (auto It = AreaExtensions.CreateConstKeyIterator(ExtensionId); It; ++It)
	{
		It.Value().ExtensionCallback(Area);
	}

	for (TSharedRef<FTabManager::FLayoutNode>& ChildNode : Area->ChildNodes)
	{
		TSharedPtr<FTabManager::FArea> ChildArea = ChildNode->AsArea();
		if (ChildArea)
		{
			ExtendAreaRecursive(ChildArea.ToSharedRef());
		}
	}
}

void FLayoutExtender::ExtendSplitter(FTabManager::FSplitter* Splitter, FTabManager::FLayoutNode* SplitterChild, FTabId TabId, ESplitterExtensionOrientation SplitterOrientation) const
{
	if (!Splitter)
	{
		return;
	}

	// No reverse iter, so might as well just use find
	TArray<FExtendedSplitter, TInlineAllocator<1>> SplitterExtensions;
	SplitterCallbackExtensions.MultiFind({ TabId, SplitterOrientation }, SplitterExtensions, true);

	for (FExtendedSplitter& SplitterExtension : SplitterExtensions)
	{
		SplitterExtension.SplitterExtensionCallback(Splitter->AsSplitter().ToSharedRef(), SplitterChild->AsShared());
	}
}
