// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaTestObjectFile.h"
#include "UbaHash.h"
#include "UbaObjectFile.h"

namespace uba
{
	UBA_DEFINE_TEST_GROUP(ObjectFile, 8);

	Vector<u8> MakeDirectiveObj(const char* directives)
	{
		u32 directivesSize = u32(strlen(directives));
		u32 rawOffset = sizeof(TestCoffHeader) + sizeof(TestCoffSection);
		u32 symbolTableOffset = rawOffset + directivesSize + 1; // Terminator after the directives, the parser scans them as a C string
		Vector<u8> data;
		data.resize(symbolTableOffset + 4); // No symbols, just the size field of an empty string table

		TestCoffHeader header;
		header.sectionCount = 1;
		header.symbolTableOffset = symbolTableOffset;
		WriteTest(data, 0, header);

		TestCoffSection section;
		memcpy(section.name, ".drectve", 8);
		section.rawOffset = rawOffset;
		section.rawSize = directivesSize;
		section.flags = 0x00100A00; // IMAGE_SCN_LNK_INFO | IMAGE_SCN_LNK_REMOVE | IMAGE_SCN_ALIGN_1BYTES
		WriteTest(data, sizeof(header), section);

		memcpy(data.data() + rawOffset, directives, directivesSize);
		u32 stringTableSize = 4;
		WriteTest(data, symbolTableOffset, stringTableSize);
		return data;
	}

	namespace
	{
		const ExportInfo* FindExport(const UnorderedExports& exports, const char* name)
		{
			auto findIt = exports.find(ToStringKeyRaw(name, strlen(name)));
			return findIt != exports.end() ? &findIt->second : nullptr;
		}

		struct ExpectedExport { const char* name; bool isData; };

		bool CheckExports(LoggerWithWriter& logger, const UnorderedExports& exports, const ExpectedExport* expected, u32 expectedCount)
		{
			CHECK_TRUE(exports.size() == expectedCount);
			for (u32 i = 0; i != expectedCount; ++i)
			{
				const ExportInfo* info = FindExport(exports, expected[i].name);
				CHECK_TRUEF(info != nullptr, TC("Export %S missing"), expected[i].name);
				CHECK_TRUEF(info->symbol == expected[i].name, TC("Export %S name mismatch: %S"), expected[i].name, info->symbol.c_str());
				CHECK_TRUEF((info->isData != 0) == expected[i].isData, TC("Export %S isData mismatch: %u"), expected[i].name, u32(info->isData));
			}
			return true;
		}
	}

	UBA_TEST(ObjectFile, CoffExportDirectives)
	{
		(void)subCtx;

		Vector<u8> obj = MakeDirectiveObj("   /DEFAULTLIB:\"libcmt\" /EXPORT:\"?data@@3HA\",DATA /EXPORT:\"?func@@YAXXZ\" /EXPORT:bare,DATA /EXPORT:\"?lower@@3HA\",data /EXPORT:priv,PRIVATE /EXPORT:\"?ord@@3HA\",@5,NONAME,DATA /EXPORT:last,DATA");
		ObjectFile* objectFile = ObjectFile::Parse(logger, ObjectFileParseMode_All, obj.data(), obj.size(), TC("directives.obj"));
		CHECK_TRUE(objectFile != nullptr);
		auto deleteObjectFile = MakeGuard([&]() { delete objectFile; });

		const ExpectedExport expected[] =
		{
			{ "?data@@3HA", true },
			{ "?func@@YAXXZ", false },
			{ "bare", true },
			{ "?lower@@3HA", true },
			{ "priv", false },
			{ "?ord@@3HA", true },
			{ "last", true },
		};
		return CheckExports(logger, objectFile->GetExplicitExports(), expected, sizeof(expected) / sizeof(expected[0]));
	}

	UBA_TEST(ObjectFile, CoffExportsObjDataFlag)
	{
		(void)subCtx;

		// Simulate an older .exi file that lost DATA when parsing a quoted export.
		std::string dataSym = "?data@@3HA";
		std::string funcSym = "?func@@YAXXZ";
		StringKey dataKey = ToStringKeyRaw(dataSym.data(), dataSym.size());
		StringKey funcKey = ToStringKeyRaw(funcSym.data(), funcSym.size());

		AllExports allExports;
		allExports.try_emplace(dataKey, ExportInfo{ dataSym, 1, 0 });
		allExports.try_emplace(funcKey, ExportInfo{ funcSym, 0, 1 });
		AllExports explicitExports;
		explicitExports.try_emplace(dataKey, ExportInfo{ dataSym, 0, 0 });
		explicitExports.try_emplace(funcKey, ExportInfo{ funcSym, 0, 1 });
		AllExternalImports externalImports;
		AllInternalImports internalImports;
		ExtraExports extraExports;

		StringBuffer<> path;
		path.Append(testRootDir).Append(TCV("exports.obj"));
		CHECK_TRUE(ObjectFile::CreateExtraFile(logger, path, TCV("TestModule"), TCV("Win64"), externalImports, internalImports, allExports, explicitExports, extraExports, true));

		ObjectFile* objectFile = ObjectFile::OpenAndParse(logger, ObjectFileParseMode_All, path.data);
		CHECK_TRUE(objectFile != nullptr);
		auto deleteObjectFile = MakeGuard([&]() { delete objectFile; });

		const ExpectedExport expected[] =
		{
			{ "?data@@3HA", true },
			{ "?func@@YAXXZ", false },
		};
		return CheckExports(logger, objectFile->GetExplicitExports(), expected, sizeof(expected) / sizeof(expected[0]));
	}
}
