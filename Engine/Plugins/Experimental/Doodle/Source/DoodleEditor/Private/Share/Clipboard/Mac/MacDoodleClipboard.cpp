// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Share/Clipboard/Mac/MacDoodleClipboard.h"
#include "Apple/ScopeAutoreleasePool.h"
#include "DoodleLog.h"
#include "ImageUtils.h"
#include "Mac/MacSystemIncludes.h"

namespace UE::Doodle
{

bool FMacDoodleClipboard::SupportsImages()
{
	return true;
}

bool FMacDoodleClipboard::CopyImage(FImageView InImage)
{
	TArray64<uint8> PngBytes;
	if (!FImageUtils::CompressImage(PngBytes, TEXT("png"), InImage))
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: image view could not be converted to PNG");
		return false;
	}

	SCOPED_AUTORELEASE_POOL;

	NSData* const PngData = [NSData dataWithBytes:PngBytes.GetData() length:PngBytes.Num()];

	NSPasteboardItem* const Item = [[[NSPasteboardItem alloc] init] autorelease];
	if (![Item setData:PngData forType:NSPasteboardTypePNG])
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: pasteboard item rejected the image data");
		return false;
	}

	// The in-process clipboard holds text only, so always use the OS clipboard.
	NSPasteboard* const Pasteboard = [NSPasteboard generalPasteboard];
	[Pasteboard clearContents];
	if (![Pasteboard writeObjects:@[Item]])
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: writing to the general pasteboard failed");
		return false;
	}

	return true;
}

} // UE::Doodle
