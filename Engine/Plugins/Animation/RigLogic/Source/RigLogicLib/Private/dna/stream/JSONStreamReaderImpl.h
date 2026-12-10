// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// *INDENT-OFF*
#ifdef DNA_BUILD_WITH_JSON_SUPPORT

    #include "dna/JSONStreamReader.h"
    #include "dna/ReaderImpl.h"
    #include "dna/TypeDefs.h"
    #include "dna/stream/StreamReaderStatus.h"

    #include <status/Provider.h>
    #include <terse/archives/json/InputArchive.h>

namespace dna {

class JSONStreamReaderImpl : public ReaderImpl<JSONStreamReader>, private StreamReaderStatus {
public:
    JSONStreamReaderImpl(BoundedIOStream* stream_, MemoryResource* memRes_);

    void unload(DataLayer layer) override;
    void read() override;

private:
    BoundedIOStream* stream;
    terse::JSONInputArchive<BoundedIOStream> archive;
};

}  // namespace dna

#endif  // DNA_BUILD_WITH_JSON_SUPPORT
// *INDENT-ON*
