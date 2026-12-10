// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/FrameNumber.h"
#include "Serialization/Archive.h"



/* FFrameNumber interface
 *****************************************************************************/

bool FFrameNumber::Serialize(FArchive& Ar)
{
	Ar << Value;
	return true;
}

FArchive& operator<<(FArchive& Ar, FFrameNumber& FrameNumber)
{
	return Ar << FrameNumber.Value;
}
