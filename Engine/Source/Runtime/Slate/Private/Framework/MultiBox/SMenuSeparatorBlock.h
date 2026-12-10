// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Framework/MultiBox/MultiBox.h"

template <>
struct TWidgetTypeTraits<class SMenuSeparatorBlock>
{
	static constexpr bool SupportsInvalidation() { return true; }
};

/**
 * Menu separator MultiBlock
 */
class FMenuSeparatorBlock
	: public FMultiBlock
{

public:

	/**
	 * Constructor
	 */
	FMenuSeparatorBlock(const FName& InExtensionHook, bool bInIsPartOfHeading);


private:

	/** FMultiBlock private interface */
	virtual TSharedRef< class IMultiBlockBaseWidget > ConstructWidget() const override;


private:

	// Friend our corresponding widget class
	friend class SMenuSeparatorBlock;

};



/**
 * Menu separator MultiBlock widget
 */
class SMenuSeparatorBlock
	: public SMultiBlockBaseWidget
{

public:

	SLATE_BEGIN_ARGS( SMenuSeparatorBlock ){}

	SLATE_END_ARGS()


	/**
	 * Builds this MultiBlock widget up from the MultiBlock associated with it
	 */
	SLATE_API virtual void BuildMultiBlockWidget(const ISlateStyle* StyleSet, const FName& StyleName) override;


	/**
	 * Construct this widget
	 *
	 * @param	InArgs	The declaration data for this widget
	 */
	SLATE_API void Construct( const FArguments& InArgs );


private:

};
