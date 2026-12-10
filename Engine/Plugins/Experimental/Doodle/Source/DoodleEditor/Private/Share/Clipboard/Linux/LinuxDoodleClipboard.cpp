// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Share/Clipboard/Linux/LinuxDoodleClipboard.h"
#include "Containers/Array.h"
#include "DoodleLog.h"
#include "ImageUtils.h"
#include "Misc/CString.h"
#include "Templates/UniquePtr.h"

THIRD_PARTY_INCLUDES_START
	#include <SDL3/SDL.h>
THIRD_PARTY_INCLUDES_END

namespace UE::Doodle
{
namespace Private
{
namespace
{

const char* const PngMimeType = "image/png";

/** PNG bytes offered on the clipboard. SDL frees it through ReleasePng. */
struct FClipboardPng
{
	TArray64<uint8> Bytes;
};

/** Returns the PNG bytes when SDL asks for the clipboard content. */
const void* SDLCALL ProvidePng(void* InUserData, const char* InMimeType, size_t* OutSize)
{
	// SDL also asks for types we did not offer (e.g. text on paste), and passes null when the clipboard is cleared.
	if (!InMimeType || FCStringAnsi::Strcmp(InMimeType, PngMimeType) != 0)
	{
		*OutSize = 0;
		return nullptr;
	}

	const FClipboardPng* const Png = static_cast<const FClipboardPng*>(InUserData);
	*OutSize = static_cast<size_t>(Png->Bytes.Num());
	return Png->Bytes.GetData();
}

void SDLCALL ReleasePng(void* InUserData)
{
	delete static_cast<FClipboardPng*>(InUserData);
}

} // Anonymous namespace
} // Private

bool FLinuxDoodleClipboard::SupportsImages()
{
	return SDL_WasInit(SDL_INIT_VIDEO) != 0;
}

bool FLinuxDoodleClipboard::CopyImage(FImageView InImage)
{
	// SDL only takes ownership of the data once video is initialized.
	if (!SupportsImages())
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: SDL video is not initialized");
		return false;
	}

	TUniquePtr<Private::FClipboardPng> Png = MakeUnique<Private::FClipboardPng>();
	if (!FImageUtils::CompressImage(Png->Bytes, TEXT("png"), InImage))
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: image view could not be converted to PNG");
		return false;
	}

	// The in-process clipboard holds text only, so always use the OS clipboard.
	// SDL owns the data from here on, even when this call fails. It calls ReleasePng when the clipboard changes or SDL shuts down.
	const char* MimeTypes[] = { Private::PngMimeType };
	if (!SDL_SetClipboardData(&Private::ProvidePng, &Private::ReleasePng, Png.Release(), MimeTypes, UE_ARRAY_COUNT(MimeTypes)))
	{
		UE_LOGF(LogDoodle, Warning, "SDL_SetClipboardData failed: %hs", SDL_GetError());
		return false;
	}

	return true;
}

} // UE::Doodle
