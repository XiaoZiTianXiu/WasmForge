// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Share/Clipboard/Windows/WindowsDoodleClipboard.h"
#include "DoodleLog.h"
#include "ImageUtils.h"
#include "Windows/WindowsApplication.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Holds the clipboard open for the lifetime of the scope */
class FScopedClipboard
{
public:
	~FScopedClipboard()
	{
		if (bClipboardOpened && !CloseClipboard())
		{
			UE_LOGF(LogDoodle, Warning, "CloseClipboard failed with error code %u", (uint32)GetLastError());
		}
	}

	bool Open()
	{
		if (!OpenClipboard(GetActiveWindow()))
		{
			UE_LOGF(LogDoodle, Warning, "OpenClipboard failed with error code %u", (uint32)GetLastError());
			return false;
		}

		bClipboardOpened = true;
		return true;
	}

	bool Empty() const
	{
		if (!EmptyClipboard())
		{
			UE_LOGF(LogDoodle, Warning, "EmptyClipboard failed with error code %u", (uint32)GetLastError());
			return false;
		}

		return true;
	}

private:
	bool bClipboardOpened = false;
};

bool BuildPng(const FImageView& InImage, TArray64<uint8>& OutBytes)
{
	if (!FImageUtils::CompressImage(OutBytes, TEXT("png"), InImage))
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: image view could not be converted to PNG");
		return false;
	}
	return true;
}

bool BuildDibV5(const FImageView& InImage, TArray64<uint8>& OutBytes)
{
	FImage ConvertedImage;
	FImageView BgraImage = InImage;
	if (InImage.Format != ERawImageFormat::BGRA8)
	{
		InImage.CopyTo(ConvertedImage, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		BgraImage = ConvertedImage;
	}

	const TArrayView64<FColor> SourcePixels = BgraImage.AsBGRA8();
	const int64 Width = BgraImage.GetWidth();
	const int64 Height = BgraImage.GetHeight();
	if (Width <= 0 || Height <= 0)
	{
		UE_LOGF(LogDoodle, Warning, "Cannot copy image: image view is empty");
		return false;
	}

	const int64 HeaderSize = sizeof(BITMAPV5HEADER);
	const int64 PixelsSize = SourcePixels.Num() * sizeof(FColor);
	OutBytes.SetNum(HeaderSize + PixelsSize);

	BITMAPV5HEADER* const Header = reinterpret_cast<BITMAPV5HEADER*>(OutBytes.GetData());
	FMemory::Memzero(Header, HeaderSize);
	Header->bV5Size        = sizeof(BITMAPV5HEADER);
	Header->bV5Width       = static_cast<LONG>(Width);
	Header->bV5Height      = static_cast<LONG>(Height);
	Header->bV5Planes      = 1;
	Header->bV5BitCount    = 32;
	Header->bV5Compression = BI_BITFIELDS;
	Header->bV5SizeImage   = static_cast<DWORD>(PixelsSize);
	Header->bV5RedMask     = 0x00FF0000;
	Header->bV5GreenMask   = 0x0000FF00;
	Header->bV5BlueMask    = 0x000000FF;
	Header->bV5AlphaMask   = 0xFF000000;
	Header->bV5CSType      = LCS_sRGB;
	Header->bV5Intent      = LCS_GM_IMAGES;

	// DIB scan lines run bottom-up.
	FColor* DestRow = reinterpret_cast<FColor*>(OutBytes.GetData() + HeaderSize);
	for (int64 Y = Height - 1; Y >= 0; --Y)
	{
		FMemory::Memcpy(DestRow, &SourcePixels[Y * Width], Width * sizeof(FColor));
		DestRow += Width;
	}

	return true;
}

/** Copies the given bytes for the given format to the already open and emptied clipboard */
bool CopyToClipboard(UINT InFormat, TConstArrayView64<uint8> InBytes)
{
	HGLOBAL ClipboardData = GlobalAlloc(GMEM_MOVEABLE, InBytes.Num());
	if (!ClipboardData)
	{
		UE_LOGF(LogDoodle, Warning, "GlobalAlloc failed for clipboard format %u with error code %u", (uint32)InFormat, (uint32)GetLastError());
		return false;
	}

	LPVOID ClipboardDataLocked = GlobalLock(ClipboardData);
	if (!ClipboardDataLocked)
	{
		UE_LOGF(LogDoodle, Warning, "GlobalLock failed for clipboard format %u with error code %u", (uint32)InFormat, (uint32)GetLastError());
		GlobalFree(ClipboardData);
		return false;
	}

	FMemory::Memcpy(ClipboardDataLocked, InBytes.GetData(), InBytes.Num());
	GlobalUnlock(ClipboardData);

	if (!SetClipboardData(InFormat, ClipboardData))
	{
		UE_LOGF(LogDoodle, Warning, "SetClipboardData failed for clipboard format %u with error code %u", (uint32)InFormat, (uint32)GetLastError());
		GlobalFree(ClipboardData);
		return false;
	}

	return true;
}

} // Anonymous namespace
} // Private

bool FWindowsDoodleClipboard::SupportsImages()
{
	return true;
}

bool FWindowsDoodleClipboard::CopyImage(FImageView InImage)
{
	const UINT PngFormat = RegisterClipboardFormat(L"PNG");
	if (PngFormat == 0)
	{
		UE_LOGF(LogDoodle, Warning, "RegisterClipboardFormat failed for PNG with error code %u", (uint32)GetLastError());
	}

	TArray64<uint8> PngBytes;
	const bool bBuiltPng = PngFormat != 0 && Private::BuildPng(InImage, PngBytes);

	TArray64<uint8> DibV5Bytes;
	const bool bBuiltDibV5 = Private::BuildDibV5(InImage, DibV5Bytes);

	if (!bBuiltPng && !bBuiltDibV5)
	{
		return false;
	}

	// The in-process clipboard holds text only, so always use the OS clipboard.
	Private::FScopedClipboard Clipboard;
	if (!Clipboard.Open() || !Clipboard.Empty())
	{
		return false;
	}

	// Copy both formats for wider support
	const bool bCopiedPng = bBuiltPng && Private::CopyToClipboard(PngFormat, PngBytes);
	const bool bCopiedDibV5 = bBuiltDibV5 && Private::CopyToClipboard(CF_DIBV5, DibV5Bytes);
	return bCopiedPng || bCopiedDibV5;
}

} // UE::Doodle
