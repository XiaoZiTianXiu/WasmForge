// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FDNACalibDNAReader;

/**
	@brief UE Interface for DNACalib Command wrappers.
*/
class IDNACalibCommand
{
public:
	virtual ~IDNACalibCommand() = default;
	virtual void Run(FDNACalibDNAReader* Output) = 0;

};
