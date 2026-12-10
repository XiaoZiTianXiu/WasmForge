// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOS/IOSCursor.h"
#include "IOS/IOSApplication.h"
#include "IOS/IOSView.h"
#include "IOS/IOSAppDelegate.h"
#include "HAL/FileManager.h"

FIOSCursor::FIOSCursor() : FGenericPlatformSoftwareCursor()
{
	memset(CursorHandles, 0, sizeof(CursorHandles));
}


FIOSCursor::~FIOSCursor()
{
}

struct FIOSCursor::CursorHandle
{
	UIImageView* ImageView;
	FVector2D HotSpot;
	int32 Width, Height;
	
	CursorHandle() :
		ImageView(nil),
		HotSpot(0,0),
		Width(0),
		Height(0)
	{}
	
	void UpdateVisibility(bool bShow) const
	{
		dispatch_async(dispatch_get_main_queue(), ^
		{
			ImageView.hidden = bShow ? NO : YES;
		});	
	}
};

void* FIOSCursor::CreateCursorFromFile(const FString& InPathToCursorWithoutExtension, FVector2D HotSpot)
{
	CursorHandle* Cursor = new CursorHandle;
	FString InPathToCursorWithExtension = InPathToCursorWithoutExtension + TEXT(".png");
	
	dispatch_async(dispatch_get_main_queue(), ^
	{
		FString AbsPathToCursorWithxtension = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead( *InPathToCursorWithExtension );
		NSString* CursorImagePath = [NSString stringWithUTF8String:TCHAR_TO_UTF8(*AbsPathToCursorWithxtension)];
		UIImage *CursorImage = [UIImage imageWithContentsOfFile:CursorImagePath];
		
		if(CursorImage == nil)
		{
			CursorImagePath = [NSString stringWithFormat:@"%@/%@", [NSBundle mainBundle].bundlePath, [NSString stringWithUTF8String:TCHAR_TO_UTF8(*InPathToCursorWithExtension)]];
			CursorImage = [UIImage imageWithContentsOfFile:CursorImagePath];
		}
		
		if(CursorImage == nil)
		{
			return;
		}
		
		Cursor->Width = static_cast<int32>(CursorImage.size.width);
		Cursor->Height = static_cast<int32>(CursorImage.size.height);

		Cursor->ImageView = [[UIImageView alloc] initWithImage:CursorImage];
		Cursor->ImageView.hidden = YES;
		[[IOSAppDelegate GetDelegate].IOSView addSubview:Cursor->ImageView];
	});
	
	Cursor->HotSpot = HotSpot;

	return Cursor;
}

void* FIOSCursor::CreateCursorFromRGBABuffer(const FColor* Pixels, int32 Width, int32 Height, FVector2D InHotSpot)
{
	CursorHandle* Cursor = new CursorHandle;

	CGColorSpaceRef ColorSpace = CGColorSpaceCreateDeviceRGB();

	CGContextRef Context = CGBitmapContextCreate(const_cast<FColor*>(Pixels), 
												 Width, 
												 Height, 
												 8, 
												 4 * Width, 
												 ColorSpace, 
												 // defines the BGRA layout in Core Graphics terms.
												 kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);

	CGImageRef CgImage = CGBitmapContextCreateImage(Context);
	dispatch_async(dispatch_get_main_queue(), ^
	{
		UIImage *CursorImage = [UIImage imageWithCGImage:CgImage];
		
		Cursor->Width = static_cast<int32>(CursorImage.size.width);
		Cursor->Height = static_cast<int32>(CursorImage.size.height);
		
		CGColorSpaceRelease(ColorSpace);
		CGContextRelease(Context);
		CGImageRelease(CgImage);
	});
	Cursor->HotSpot = InHotSpot;
	return Cursor;
}

inline const FIOSCursor::CursorHandle* FIOSCursor::GetCursorHandle(EMouseCursor::Type Type) const
{
	return Type == EMouseCursor::None ? CursorHandles[Type] : ( CursorHandles[Type] ? CursorHandles[Type] : CursorHandles[EMouseCursor::Default] );
}

void FIOSCursor::Show(bool bInShow)
{
	FGenericPlatformSoftwareCursor::Show(bInShow);

	CursorHandle* Cursor = CursorHandles[GetType()];
	if(Cursor)
	{
		Cursor->UpdateVisibility(bShow);
	}	
}

void FIOSCursor::SetPosition(const int32 X, const int32 Y)
{
	FGenericPlatformSoftwareCursor::SetPosition(X, Y);
	EMouseCursor::Type Type = GetType();
	const CursorHandle* Cursor = GetCursorHandle(Type);
	if(Cursor)
	{
		FVector2D CursorPosition = GetPosition();
		dispatch_async(dispatch_get_main_queue(), ^
		{
			FIOSView* IOSView = [IOSAppDelegate GetDelegate].IOSView;
			double scaleX = IOSView.frame.size.width / IOSView.ViewSize.width;
			double scaleY = IOSView.frame.size.height / IOSView.ViewSize.height;
			Cursor->ImageView.frame = CGRectMake((CursorPosition.X - Cursor->HotSpot.X) * scaleX, (CursorPosition.Y - Cursor->HotSpot.Y) * scaleY, Cursor->Width * scaleX, Cursor->Height * scaleY);
		});		
	}
}

void FIOSCursor::SetType(const EMouseCursor::Type InNewCursor)
{
	EMouseCursor::Type PrevType = GetType();
	if(PrevType != InNewCursor)
	{
		const CursorHandle* PrevCursor = GetCursorHandle(PrevType);
		const CursorHandle* NewCursor = GetCursorHandle(InNewCursor);
		
		if(PrevCursor != NewCursor)
		{
			if(PrevCursor)
			{
				NewCursor->UpdateVisibility(false);
			}
			if(NewCursor)
			{
				NewCursor->UpdateVisibility(bShow);
			}
		}
	}
	FGenericPlatformSoftwareCursor::SetType(InNewCursor);
}

void FIOSCursor::SetTypeShape(EMouseCursor::Type InCursorType, void* InCursorHandle)
{
	CursorHandle* NewCursor = static_cast<CursorHandle*>(InCursorHandle);
	CursorHandle* PrevCursor = CursorHandles[InCursorType];
	CursorHandles[InCursorType] = NewCursor;
	
	if( GetCursorHandle(GetType()) == NewCursor )
	{
		if(PrevCursor)
		{
			PrevCursor->UpdateVisibility(false);
		}
		NewCursor->UpdateVisibility(bShow);
	}
}

void FIOSCursor::GetSize(int32& Width, int32& Height) const
{
	const CursorHandle* Cursor = GetCursorHandle(GetType());
	if(Cursor)
	{
		Width = Cursor->Width;
		Height = Cursor->Height;
	}
	else
	{
		FGenericPlatformSoftwareCursor::GetSize(Width, Height);
	}
}
