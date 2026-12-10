// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "vdecmpeg4_Types.h"
#include "M4Global.h"

namespace vdecmpeg4
{

struct M4BitstreamHeaderInfo
{
	struct
	{
		uint16 	mQuantType : 1;
		uint32	mRounding  : 1;
	} mFlags;

	uint16		 		mQuant;					// 1-31

	uint8*				mInvQuantIntra;			//!< dequantizer matrix for INTRA block
	uint8*				mInvQuantInter;			//!< dequantizer matrix for INTER block

};

}


