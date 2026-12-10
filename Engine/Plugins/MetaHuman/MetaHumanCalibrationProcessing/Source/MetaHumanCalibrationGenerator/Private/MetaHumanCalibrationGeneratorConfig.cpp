// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationGeneratorConfig.h"

TValueOrError<void, FString> UMetaHumanCalibrationGeneratorConfig::CheckConfigValidity() const
{
	if (BoardPatternHeight <= 0)
	{
		return MakeError(TEXT("Chessboard pattern height is 0"));
	}

	if (BoardPatternWidth <= 0)
	{
		return MakeError(TEXT("Chessboard pattern width is 0"));
	}

	if (FMath::IsNearlyZero(BoardSquareSize) || BoardSquareSize < 0.0f)
	{
		return MakeError(TEXT("Chessboard square size is 0.0"));
	}

	return MakeValue();
}