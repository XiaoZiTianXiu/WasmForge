// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "dnacalib/Defs.h"
#include "dnacalib/types/Aliases.h"

namespace dnac {

class DNACalibDNAReader;

/**
    @brief Command is an abstract class whose implementations are expected to modify the DNA provided in the run() method in some
   way.
*/
class DNACAPI Command {
public:
    virtual ~Command();
    virtual void run(DNACalibDNAReader* output) = 0;
};

}  // namespace dnac
