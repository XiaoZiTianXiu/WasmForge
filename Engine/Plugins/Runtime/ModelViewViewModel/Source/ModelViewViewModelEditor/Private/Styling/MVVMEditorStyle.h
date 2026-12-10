// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * 
 */
class FMVVMEditorStyle : public FSlateStyleSet
{

public:
	static void CreateInstance();
	static void DestroyInstance();

	static FMVVMEditorStyle& Get()
	{
		check(Instance);
		return *Instance;
	}

private:
	FMVVMEditorStyle();
	FMVVMEditorStyle(const FMVVMEditorStyle&) = delete;
	FMVVMEditorStyle& operator=(const FMVVMEditorStyle&) = delete;
	~FMVVMEditorStyle();
	struct FCustomDeleter
	{
		void operator()(FMVVMEditorStyle* Ptr) const 
		{
			delete Ptr;
		}
	};
	static TUniquePtr<FMVVMEditorStyle, FCustomDeleter> Instance;
};
