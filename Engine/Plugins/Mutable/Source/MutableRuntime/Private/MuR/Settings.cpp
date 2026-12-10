// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/Settings.h"

namespace UE::Mutable::Private
{

    void FSettings::SetProfile( bool bEnabled )
    {
        bProfile = bEnabled;
    }


    void FSettings::SetWorkingMemoryBytes( uint64 Bytes )
    {
        WorkingMemoryBytes = Bytes;
    }


    void FSettings::SetImageCompressionQuality( int32 Quality )
    {
        ImageCompressionQuality = Quality;
    }

}
