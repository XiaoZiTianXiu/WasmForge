// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/MultiBox/SToolBarButtonBlock.h"

struct FButtonArgs;
/**
 * Horizontal Button Row MultiBlock
 */
class FUniformToolbarButtonBlock
	: public FToolBarButtonBlock
{

public:

	/**
	 * Constructor
	 *
	 * @param	ButtonArgs The Parameters object which will provide the data to initialize the button
	 */
	SLATE_API FUniformToolbarButtonBlock( FButtonArgs ButtonArgs);

	
	/**
	 * Allocates a widget for this type of MultiBlock.  Override this in derived classes.
	 *
	 * @return  MultiBlock widget object
	 */
	 SLATE_API virtual TSharedRef< class IMultiBlockBaseWidget > ConstructWidget() const override;

};

class SUniformToolbarButtonBlock
	: public SToolBarButtonBlock
{
	
};

