// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"
#include "Framework/Docking/TabManager.h"

typedef TFunction<void(TSharedRef<FTabManager::FArea>)> FAreaExtension;

/** 
 * SplitterChild is the child that extensions should insert before / after to be next to their requested tab 
 *
 * Ex: Splitter->InsertAfter(SplitterChild, FTabManager::NewStack()->SetSizeCoefficient(0.5f));
 */
typedef TFunction<void(
	TSharedRef<FTabManager::FSplitter> /* Splitter */, TSharedRef<FTabManager::FLayoutNode> /* SplitterChild */
	)> FSplitterExtension;

/** Extension position enumeration */
enum class ELayoutExtensionPosition
{
	/** Extend the layout before the specified element */
	Before,
	/** Extend the layout after the specified element */
	After,

	/** Extend the layout above the specified element in the parent splitter, orientation agnositic */
	Above,
	/** Extend the layout below the specified element in the parent splitter, orientation agnositic */
	Below,
};

/** Used to control where splitter extension runs on a per-orientation basis */
enum class ESplitterExtensionOrientation
{
	/** Extend the layout in first parent splitter of the given tab. Used with delegate driven extensions. */
	ParentSplitter,
	/** Extend the layout in first horizontal parent splitter of the given tab. Used with delegate driven extensions. */
	ParentHorizontalSplitter,
	/** Extend the layout in first vertical parent splitter of the given tab. Used with delegate driven extensions. */
	ParentVerticalSplitter,
};

/** Class used for extending default layouts */
class FLayoutExtender : public TSharedFromThis<FLayoutExtender>
{
public:

	/**
	 * Extend the layout by defining a tab before or after the specified predicate tab ID
	 *
	 * @param PredicateTabId		The existing tab to place the extended tab before/after
	 * @param Position				Whether to place the new tab before or after this tab
	 * @param TabToAdd				The new tab definition
	 */
	SLATE_API void ExtendLayout(FTabId PredicateTabId, ELayoutExtensionPosition Position, FTabManager::FTab TabToAdd);

	/**
	 * ExtendLayout but for splitters. But accepts a delegate to call & spitter orientation to extend.
	 * Supports size coefficients when inserting via: GetChildNodes->SetLayoutSizeCoefficient & SetSizeCoefficient
	 *
	 * @param PredicateTabId		The existing tab to place the extended tab before/after
	 * @param SplitterOrientation	Orientation to run this splitter extension on
	 * @param SplitterExtension		Callback to extend the splitter
	 */
	SLATE_API void ExtendSplitter(FTabId PredicateTabId, ESplitterExtensionOrientation SplitterOrientation, const FSplitterExtension& SplitterExtension);


	/**
	 * Extend the area identified by the specified extension ID
	 *
	 * @param ExtensionId			The ID of the area to extend (FTabManager::FArea::ExtensionId)
	 * @param AreaExtensions		A callback to call with the default layout for the desired area
	 */
	SLATE_API void ExtendArea(FName ExtensionId, const FAreaExtension& AreaExtension);

	/**
	 * Extend the tab stack identified by the specified extension ID
	 *
	 * @param ExtensionId			The ID of the area to extend (FTabManager::FStack::ExtensionId)
	 * @param AreaExtensions		A callback to call with the default layout for the desired area
	 * @param Position				Whether to place the new tab at the start or end of this stack. Above and below are not used for this case.
	 * @param TabToAdd				The new tab definition
	 * @param bShouldBeForegrounded	Whether the tab should be foregrounded, first foreground tab found when applying extension will be used. So competing foregrounded tabs are not handled.
	 */
	SLATE_API void ExtendStack(FName ExtensionId, ELayoutExtensionPosition Position, FTabManager::FTab TabToAdd, bool bShouldBeForegrounded=false);


	/**
	 * Populate the specified container with the tabs that relate to the specified tab ID
	 *
	 * @param TabId					The existing tab that may be extended
	 * @param Position				The position to acquire extensions for (before/after)
	 * @param OutValues				The container to populate with extended tabs
	 */
	template<typename AllocatorType>
	void FindTabExtensions(FTabId TabId, ELayoutExtensionPosition Position, TArray<FTabManager::FTab, AllocatorType>& OutValues) const
	{
		OutValues.Reset();

		TArray<FExtendedTab, TInlineAllocator<2>> Extensions;
		TabExtensions.MultiFind(TabId, Extensions, true);

		for (FExtendedTab& Extension : Extensions)
		{
			if (Extension.Position == Position)
			{
				OutValues.Add(Extension.TabToAdd);
			}
		}
	}

	/**
	 * Populate the specified container with the tabs that relate to the specified stack
	 *
	 * @param TabId					The existing tab that may be extended
	 * @param Position				The position to acquire extensions for (before/after)
	 * @param OutValues				The container to populate with extended tabs
	 */
	template<typename AllocatorType>
	void FindStackExtensions(FName ExtensionID, ELayoutExtensionPosition Position, TArray<FTabManager::FTab, AllocatorType>& OutValues) const
	{
		OutValues.Reset();

		TArray<FExtendedTab, TInlineAllocator<2>> Extensions;
		StackExtensions.MultiFind(ExtensionID, Extensions, true);

		for (FExtendedTab& Extension : Extensions)
		{
			if (Extension.Position == Position)
			{
				OutValues.Add(Extension.TabToAdd);
			}
		}
	}
	
	FTabId FindFirstForegroundTab(FName ExtensionID) const
	{
		TArray<FExtendedTab, TInlineAllocator<2>> Extensions;
		StackExtensions.MultiFind(ExtensionID, Extensions, true);

		for (FExtendedTab& Extension : Extensions)
		{
			if (Extension.bShouldBeForegrounded)
			{
				return Extension.TabToAdd.TabId;
			}
		}
		
		return FTabId();
	}

	/**
	 * Recursively extend the specified area
	 */
	void ExtendAreaRecursive(const TSharedRef<FTabManager::FArea>& Area) const;

	/** Extend a specific splitter for a given tab / position pair */
	void ExtendSplitter(FTabManager::FSplitter* Splitter, FTabManager::FLayoutNode* SplitterChild, FTabId TabId, ESplitterExtensionOrientation SplitterOrientation) const;

private:
	
	/** Extended tab information */
	struct FExtendedTab
	{
		FExtendedTab(ELayoutExtensionPosition InPosition, const FTabManager::FTab& InTabToAdd, bool bInShouldBeForegrounded=false)
			: Position(InPosition), TabToAdd(InTabToAdd), bShouldBeForegrounded(bInShouldBeForegrounded)
		{}

		/** The tab position */
		ELayoutExtensionPosition Position;
		/** The tab definition */
		FTabManager::FTab TabToAdd;
		/** Whether the tab should be foregrounded, competing foregrounded tabs are not handled */ 
		bool bShouldBeForegrounded;
	};

	/** Extended area information */
	struct FExtendedArea
	{
		FExtendedArea(const FAreaExtension& InExtensionCallback)
			: ExtensionCallback(InExtensionCallback)
		{}

		/** The area extension callback */
		FAreaExtension ExtensionCallback;
	};

	/** Extended splitter information */
	struct FExtendedSplitter
	{
		FExtendedSplitter(const FSplitterExtension& InExtensionCallback)
			: SplitterExtensionCallback(InExtensionCallback)
		{}

		/** The splitter extension callback */
		FSplitterExtension SplitterExtensionCallback;
	};

	/**
	 * Populate the specified container with the callback extensions that relate to the specified splitter
	 *
	 * @param TabId					The existing tab contained by some splitter
	 * @param SplitterOrientation	The splitter orientation to acquire extensions for
	 * @param OutValues				Splitter callback extensions for given tab / position pair
	 */
	template<typename AllocatorType>
	void FindSplitterExtensions(FTabId TabId, ESplitterExtensionOrientation SplitterOrientation, TArray<FExtendedSplitter, AllocatorType>& OutValues) const
	{
		OutValues.Reset();
		SplitterCallbackExtensions.MultiFind({ TabId, SplitterOrientation }, OutValues, true);
	}

	/** Map of extensions for tabs */
	TMultiMap<FTabId, FExtendedTab> TabExtensions;

	/** Map of extensions for stacks */
	TMultiMap<FName, FExtendedTab> StackExtensions;

	/** Map of callback-driven extensions for splitters */
	TMultiMap<TPair<FTabId, ESplitterExtensionOrientation>, FExtendedSplitter> SplitterCallbackExtensions;

	/** Map of extensions for areas */
	TMultiMap<FName, FExtendedArea> AreaExtensions;
};
