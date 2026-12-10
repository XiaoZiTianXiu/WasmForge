// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Framework/Text/IRun.h"
#include "Framework/Text/IRunRenderer.h"
#include "Types/SlateVector2.h"

class ILayoutBlock
{
public:

	virtual ~ILayoutBlock() = default;

	virtual TSharedRef< class IRun > GetRun() const = 0;
	virtual FTextRange GetTextRange() const = 0;
	/** Returns the size of this layout block. */
	virtual FVector2f GetBlockSize() const
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return FVector2f(GetSize());
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
	UE_DEPRECATED( 5.9, "Use GetBlockSize instead that uses a FVector2f." )
	virtual FVector2D GetSize() const = 0;
	virtual FLayoutBlockTextContext GetTextContext() const = 0;
	virtual TSharedPtr< class IRunRenderer > GetRenderer() const = 0;

	/** Sets the content-space position of this block's top-left corner. Does not include scroll, margin, or justification. */
	virtual void SetLocation( const FVector2f& InLocation )
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		SetLocationOffset(FVector2D(InLocation));
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	};
	/**
	 * Content-space position of this block's top-left corner. Does not include scroll, margin, or justification.
	 * Add FTextLayout::GetVerticalDisplayOffset() and GetLineViewHorizontalDisplayOffset() to get the final display-space position.
	 */
	virtual FVector2f GetLocation() const
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return FVector2f(GetLocationOffset());
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	UE_DEPRECATED( 5.9, "Use SetLocation instead that uses a FVector2f." )
	virtual void SetLocationOffset( const FVector2D& InLocationOffset ) = 0;
	UE_DEPRECATED( 5.9, "Use GetLocation instead that uses a FVector2f." )
	virtual FVector2D GetLocationOffset() const = 0;
};
