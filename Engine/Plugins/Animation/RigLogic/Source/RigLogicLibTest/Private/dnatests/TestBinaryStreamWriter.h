// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "dnatests/Defs.h"

#include "dna/BinaryStreamReader.h"
#include "dna/BinaryStreamWriter.h"

#include <pma/resources/DefaultMemoryResource.h>

class BinaryStreamWriterTest : public ::testing::Test {
public:
    ~BinaryStreamWriterTest();

protected:
    void SetUp() override {
        stream = pma::makeScoped<trio::MemoryStream>();
        writer = dna::BinaryStreamWriter::create(stream.get(), &memRes);
        reader = dna::BinaryStreamReader::create(stream.get(), {}, &memRes);
    }

    void TearDown() override {
        dna::BinaryStreamReader::destroy(reader);
        dna::BinaryStreamWriter::destroy(writer);
    }

protected:
    pma::ScopedPtr<trio::MemoryStream, pma::FactoryDestroy<trio::MemoryStream>> stream;
    pma::DefaultMemoryResource memRes;
    dna::BinaryStreamWriter* writer;
    dna::BinaryStreamReader* reader;
};
