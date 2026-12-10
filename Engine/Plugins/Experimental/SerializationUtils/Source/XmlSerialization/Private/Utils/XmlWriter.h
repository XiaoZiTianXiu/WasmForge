// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Serialization/Archive.h"

#include "pugixml.hpp"

class FXmlWriter : public pugi::xml_writer
{
public:
	FXmlWriter(	FArchive* const InStream) : Stream(InStream) {}

	virtual void write(const void* data, size_t size) override
	{
		if (Stream != nullptr)
		{
			Stream->Serialize(const_cast<void*>(data), size);
		}
	}
private:
	FArchive* const Stream;
};
