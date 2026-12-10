// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterEyes.h"

bool FMetaHumanCharacterEyesSettings::operator==(const FMetaHumanCharacterEyesSettings& InOther) const
{
	return EyeLeft == InOther.EyeLeft &&
		EyeRight == InOther.EyeRight;
}

bool FMetaHumanCharacterEyesSettings::operator!=(const FMetaHumanCharacterEyesSettings& InOther) const
{
	return !(*this == InOther);
}

bool FMetaHumanCharacterEyeProperties::operator==(const FMetaHumanCharacterEyeProperties& InOther) const
{
	return Iris == InOther.Iris &&
		Pupil == InOther.Pupil &&
		Cornea == InOther.Cornea &&
		Sclera == InOther.Sclera;
}

bool FMetaHumanCharacterEyeProperties::operator!=(const FMetaHumanCharacterEyeProperties& InOther) const
{
	return !(*this == InOther);
}