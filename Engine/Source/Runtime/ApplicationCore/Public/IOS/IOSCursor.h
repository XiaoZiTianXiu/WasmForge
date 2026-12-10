// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericPlatformSoftwareCursor.h"
#include "GenericPlatform/ICursor.h"
#include "Math/IntRect.h"

class FIOSCursor : public FGenericPlatformSoftwareCursor
{
public:
	FIOSCursor();
	virtual ~FIOSCursor();

	virtual bool IsCreateCursorFromRGBABufferSupported() const override { return true; }

	virtual void* CreateCursorFromFile(const FString& InPathToCursorWithoutExtension, FVector2D HotSpot) override;
	virtual void* CreateCursorFromRGBABuffer(const FColor* Pixels, int32 Width, int32 Height, FVector2D InHotSpot) override;

	virtual void SetPosition(const int32 X, const int32 Y) override;
	virtual void SetType(const EMouseCursor::Type InNewCursor) override;
	virtual void SetTypeShape(EMouseCursor::Type InCursorType, void* CursorHandle) override;
	virtual void Show(bool bInShow) override;
	virtual void GetSize(int32& Width, int32& Height) const override;

private:
	struct CursorHandle;
	CursorHandle* CursorHandles[EMouseCursor::TotalCursorCount];
	
	inline const CursorHandle* GetCursorHandle(EMouseCursor::Type Type) const;
};
