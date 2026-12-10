// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NameTypes.h"

class UObject;

namespace UE::MTF::Report
{
	MODULARTESTFRAMEWORK_API void AssertTrue              (const TCHAR* File, int32 Line, const TCHAR* What, bool Condition);
	MODULARTESTFRAMEWORK_API void AssertFalse             (const TCHAR* File, int32 Line, const TCHAR* What, bool Condition);
	MODULARTESTFRAMEWORK_API void AssertIsValid           (const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object);
	MODULARTESTFRAMEWORK_API void AssertNull              (const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object);
	MODULARTESTFRAMEWORK_API void AssertEqual_Int         (const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Expected);
	MODULARTESTFRAMEWORK_API void AssertEqual_Float       (const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Expected, float Tolerance = 1.e-4f);
	MODULARTESTFRAMEWORK_API void AssertEqual_Name        (const TCHAR* File, int32 Line, const TCHAR* What, FName Actual, FName Expected);
	MODULARTESTFRAMEWORK_API void AssertEqual_String      (const TCHAR* File, int32 Line, const TCHAR* What, const FString& Actual, const FString& Expected);
	MODULARTESTFRAMEWORK_API void AssertGreaterThan_Int   (const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Threshold);
	MODULARTESTFRAMEWORK_API void AssertLessThan_Int      (const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Threshold);
	MODULARTESTFRAMEWORK_API void AssertGreaterThan_Float (const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Threshold, float Tolerance = 1.e-4f);
	MODULARTESTFRAMEWORK_API void AssertLessThan_Float    (const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Threshold, float Tolerance = 1.e-4f);

	MODULARTESTFRAMEWORK_API bool RequireTrue             (const TCHAR* File, int32 Line, const TCHAR* What, bool Condition);
	MODULARTESTFRAMEWORK_API bool RequireFalse            (const TCHAR* File, int32 Line, const TCHAR* What, bool Condition);
	MODULARTESTFRAMEWORK_API bool RequireIsValid          (const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object);
	MODULARTESTFRAMEWORK_API bool RequireNull             (const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object);
	MODULARTESTFRAMEWORK_API bool RequireEqual_Int        (const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Expected);
	MODULARTESTFRAMEWORK_API bool RequireEqual_Float      (const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Expected, float Tolerance = 1.e-4f);
	MODULARTESTFRAMEWORK_API bool RequireEqual_Name       (const TCHAR* File, int32 Line, const TCHAR* What, FName Actual, FName Expected);
	MODULARTESTFRAMEWORK_API bool RequireEqual_String     (const TCHAR* File, int32 Line, const TCHAR* What, const FString& Actual, const FString& Expected);
}
