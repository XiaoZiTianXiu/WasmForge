// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "Framework/Text/IRun.h"
#include "Framework/Text/ILayoutBlock.h"

class FWidgetLayoutBlock : public ILayoutBlock
{
public:

	static TSharedRef< FWidgetLayoutBlock > Create( const TSharedRef< IRun >& InRun, const TSharedRef< SWidget >& InWidget, const FTextRange& InRange, UE::Slate::FDeprecateVector2DParameter InSize, const FLayoutBlockTextContext& InTextContext, const TSharedPtr< IRunRenderer >& InRenderer )
	{
		return MakeShareable( new FWidgetLayoutBlock( InRun, InWidget, InRange, InSize, InTextContext, InRenderer ) );
	}

	virtual ~FWidgetLayoutBlock() = default;

	virtual TSharedRef< IRun > GetRun() const override { return Run; }

	virtual FTextRange GetTextRange() const override { return Range; }

	virtual FVector2f GetBlockSize() const override { return Size; }

	virtual FLayoutBlockTextContext GetTextContext() const override { return TextContext; }

	virtual TSharedPtr< IRunRenderer > GetRenderer() const override { return Renderer; }

	TSharedRef< SWidget > GetWidget() const { return Widget; }

	virtual void SetLocation( const FVector2f& InBaseLocation ) override { BaseLocation = InBaseLocation; }
	virtual FVector2f GetLocation() const override { return BaseLocation; }

PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual FVector2D GetSize() const override { return FVector2D(GetBlockSize()); }
	virtual void SetLocationOffset( const FVector2D& InLocationOffset ) override { SetLocation(FVector2f(InLocationOffset)); }
	virtual FVector2D GetLocationOffset() const override { return FVector2D(GetLocation()); }
PRAGMA_ENABLE_DEPRECATION_WARNINGS

private:

	static TSharedRef< FWidgetLayoutBlock > Create( const FWidgetLayoutBlock& Block )
	{
		return MakeShareable( new FWidgetLayoutBlock( Block ) );
	}

	FWidgetLayoutBlock( const TSharedRef< IRun >& InRun, const TSharedRef< SWidget >& InWidget, const FTextRange& InRange, FVector2f InSize, const FLayoutBlockTextContext& InTextContext, const TSharedPtr< IRunRenderer >& InRenderer )
		: Run( InRun )
		, Widget( InWidget )
		, Range( InRange )
		, Size( InSize )
		, BaseLocation( ForceInitToZero )
		, TextContext( InTextContext )
		, Renderer( InRenderer )
	{

	}

	FWidgetLayoutBlock( const FWidgetLayoutBlock& Block )
		: Run( Block.Run )
		, Widget( Block.Widget )
		, Range( Block.Range )
		, Size( Block.Size )
		, BaseLocation( ForceInitToZero )
		, TextContext( Block.TextContext )
		, Renderer( Block.Renderer )
	{

	}

private:

	TSharedRef< IRun > Run;
	TSharedRef< SWidget > Widget;

	FTextRange Range;
	FVector2f Size;
	FVector2f BaseLocation;
	FLayoutBlockTextContext TextContext;
	TSharedPtr< IRunRenderer > Renderer;
};
