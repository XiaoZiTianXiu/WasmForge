// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlateTool.h"

namespace UE::Doodle
{

bool FSlateTool::IsActive() const
{
	return bActive;
}

void FSlateTool::Start(const FSlateToolContext& InContext)
{
	if (!bActive && ensure(Impl.IsValid()))
	{
		bActive = true;
		Impl->Start(InContext);
	}
}

void FSlateTool::Update(const FSlateToolContext& InContext)
{
	if (bActive && ensure(Impl.IsValid()))
	{
		Impl->Update(InContext);
	}
}

void FSlateTool::Commit(const FSlateToolContext& InContext)
{
	if (bActive && ensure(Impl.IsValid()))
	{
		Impl->Commit(InContext);
	}
}

void FSlateTool::End(const FSlateToolContext& InContext)
{
	if (bActive && ensure(Impl.IsValid()))
	{
		bActive = false;
		Impl->End(InContext);
	}
}

int32 FSlateTool::Paint(const FSlateToolPaintArgs& InArgs) const
{
	if (ensure(Impl.IsValid()))
	{
		if (const TOptional<int32> LayerId = Impl->Paint(InArgs))
		{
			return *LayerId;
		}
	}
	return InArgs.LayerId;
}

EMouseCursor::Type FSlateTool::CursorQuery() const
{
	if (ensure(Impl.IsValid()))
	{
		if (const TOptional<EMouseCursor::Type> CursorType = Impl->CursorQuery())
		{
			return *CursorType;
		}
	}
	return EMouseCursor::Default;
}

} // UE::Doodle
