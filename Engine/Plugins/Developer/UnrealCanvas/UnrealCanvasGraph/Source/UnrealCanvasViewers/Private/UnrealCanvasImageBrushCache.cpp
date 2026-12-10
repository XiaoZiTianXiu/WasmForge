// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasImageBrushCache.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "HAL/FileManager.h"
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasViewersModule.h"

FUnrealCanvasImageBrushCache& FUnrealCanvasImageBrushCache::Get()
{
	static FUnrealCanvasImageBrushCache Instance;
	return Instance;
}

FName FUnrealCanvasImageBrushCache::MakeResourceName(const FString& AbsolutePath, int32 MaxDim)
{
	if (AbsolutePath.IsEmpty())
	{
		return NAME_None;
	}

	const FDateTime ModifiedTime = IFileManager::Get().GetTimeStamp(*AbsolutePath);

	// Path + size + mtime. The mtime is the part that matters: a node re-run writes new bytes into
	// the same version directory, and without it the second run would keep showing the first one's
	// picture until the editor restarted.
	return FName(*FString::Printf(
		TEXT("Unreal Canvas.%s@%d#%lld"), *AbsolutePath, MaxDim, ModifiedTime.GetTicks()));
}

TSharedPtr<FSlateDynamicImageBrush> FUnrealCanvasImageBrushCache::Find(FName ResourceName) const
{
	if (const TWeakPtr<FSlateDynamicImageBrush>* Existing = Brushes.Find(ResourceName))
	{
		return Existing->Pin();
	}

	return nullptr;
}

TSharedPtr<FSlateDynamicImageBrush> FUnrealCanvasImageBrushCache::Store(
	FName ResourceName,
	const FUnrealCanvasDecodedImage& Image)
{
	if (ResourceName.IsNone() || !Image.IsValid())
	{
		return nullptr;
	}

	if (const TSharedPtr<FSlateDynamicImageBrush> Existing = Find(ResourceName))
	{
		return Existing;
	}

	const TSharedPtr<FSlateDynamicImageBrush> Brush = FSlateDynamicImageBrush::CreateWithImageData(
		ResourceName, FVector2f(static_cast<float>(Image.Width), static_cast<float>(Image.Height)), Image.Pixels);

	if (!Brush.IsValid())
	{
		UE_LOGF(LogUnrealCanvasViewers, Warning,
			"[UnrealCanvasViewers] Slate refused an image resource for '%ls'.", *ResourceName.ToString());
		return nullptr;
	}

	// Cheap enough to sweep on every insert, and it keeps the map's size proportional to what is on
	// screen rather than to how many results the user has scrolled past.
	RemoveDeadEntries();
	Brushes.Add(ResourceName, Brush);

	return Brush;
}

int32 FUnrealCanvasImageBrushCache::NumLive() const
{
	int32 Count = 0;
	for (const TPair<FName, TWeakPtr<FSlateDynamicImageBrush>>& Pair : Brushes)
	{
		Count += Pair.Value.IsValid() ? 1 : 0;
	}

	return Count;
}

void FUnrealCanvasImageBrushCache::RemoveDeadEntries()
{
	for (auto It = Brushes.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}
