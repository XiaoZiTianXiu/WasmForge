// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringView.h"

struct FDMComponentPathSegment;

/** A path such as Name.Component.Component[2].Value */
struct FDMComponentPath
{
	static constexpr TCHAR Separator = '.';
	static constexpr TCHAR ParameterOpen = '[';
	static constexpr TCHAR ParameterClose = ']';

	FDMComponentPath() = delete;
	DYNAMICMATERIAL_API FDMComponentPath(FStringView InPath);
	DYNAMICMATERIAL_API FDMComponentPath(const FString& InPathString);

	DYNAMICMATERIAL_API bool IsLeaf() const;

	/**
	 * Extracts the first component and removes it from the path
	 */
	DYNAMICMATERIAL_API FDMComponentPathSegment GetFirstSegment();

protected:
	FStringView Path;
};

/** Represents a single part of a component path */
struct FDMComponentPathSegment
{
	friend struct FDMComponentPath;

	DYNAMICMATERIAL_API FDMComponentPathSegment(FStringView InToken, FStringView InParameter);

	FStringView GetToken() const { return Token; }

	DYNAMICMATERIAL_API bool HasParameter() const;

	DYNAMICMATERIAL_API bool GetParameter(int32& OutParameter) const;

	DYNAMICMATERIAL_API bool GetParameter(FString& OutParameter) const;

protected:
	FStringView Token;
	FStringView Parameter;
};
