// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaDirectoryIterator.h"
#include "UbaFile.h"
#include "UbaFileAccessor.h"
#include "UbaFileMapping.h"
#include "UbaMap.h"
#include "UbaWineFileSystem.h"

UBA_DEFINE_TEST_GROUP(WineFs, 181)

namespace uba
{
#if PLATFORM_WINDOWS
	// Direct linux file system access under wine must give exactly the same answers as wine itself

	struct WineFsTestEntry
	{
		u64 lastWritten;
		u64 size;
		u64 id;
		u32 attributes;
		u32 volumeSerial;
	};

	struct WineFsTestDir
	{
		DirectoryInfo info = {};
		bool gotInfo = false;
		bool result = false;
		Map<TString, WineFsTestEntry> entries;
	};

	static void CollectDir(Logger& logger, StringView dir, bool direct, WineFsTestDir& out)
	{
		WineFs_SetEnabled(direct);
		out.result = TraverseDir(logger, dir,
			[&](const DirectoryEntry& e) { out.entries[TString(e.name, e.nameLen)] = { e.lastWritten, e.size, e.id, e.attributes, e.volumeSerial }; },
			true,
			[&](const DirectoryInfo& di) { out.info = di; out.gotInfo = true; });
	}

	struct WineFsCompareContext
	{
		Vector<TString> paths;
		u32 dirCount = 0;
		u32 directDirCount = 0;
	};

	static bool CompareDir(LoggerWithWriter& logger, StringView dir, u32 depthLeft, WineFsCompareContext& context)
	{
		WineFsTestDir wine;
		WineFsTestDir direct;
		CollectDir(logger, dir, false, wine);
		u64 directBefore = WineFs_GetStats().direct;
		CollectDir(logger, dir, true, direct);
		bool usedDirect = WineFs_GetStats().direct != directBefore;

		++context.dirCount;
		if (usedDirect)
			++context.directDirCount;

		CHECK_TRUEF(wine.result == direct.result, TC("%s: TraverseDir returned %u from wine and %u direct"), dir.data, wine.result, direct.result);
		CHECK_TRUEF(wine.gotInfo == direct.gotInfo, TC("%s: Directory info mismatch"), dir.data);
		if (wine.gotInfo)
			CHECK_TRUEF(wine.info.attributes == direct.info.attributes && wine.info.volumeSerial == direct.info.volumeSerial && wine.info.id == direct.info.id,
				TC("%s: Directory info wine (attr 0x%x serial %u id %llu) direct (attr 0x%x serial %u id %llu)"), dir.data,
				wine.info.attributes, wine.info.volumeSerial, wine.info.id, direct.info.attributes, direct.info.volumeSerial, direct.info.id);
		CHECK_TRUEF(wine.entries.size() == direct.entries.size(), TC("%s: %llu entries from wine, %llu direct"), dir.data, u64(wine.entries.size()), u64(direct.entries.size()));

		for (auto& kv : wine.entries)
		{
			auto findIt = direct.entries.find(kv.first);
			CHECK_TRUEF(findIt != direct.entries.end(), TC("%s: %s found by wine but not direct"), dir.data, kv.first.c_str());
			const WineFsTestEntry& w = kv.second;
			const WineFsTestEntry& d = findIt->second;
			CHECK_TRUEF(w.lastWritten == d.lastWritten && w.size == d.size && w.id == d.id && w.attributes == d.attributes && w.volumeSerial == d.volumeSerial,
				TC("%s\\%s: wine (attr 0x%x time %llu size %llu id %llu serial %u) direct (attr 0x%x time %llu size %llu id %llu serial %u)"), dir.data, kv.first.c_str(),
				w.attributes, w.lastWritten, w.size, w.id, w.volumeSerial, d.attributes, d.lastWritten, d.size, d.id, d.volumeSerial);

			StringBuffer<> child(dir);
			child.EnsureEndsWithSlash().Append(kv.first);
			context.paths.push_back(child.ToString());
			if (depthLeft && IsDirectory(w.attributes))
				if (!CompareDir(logger, child, depthLeft - 1, context))
					return false;
		}
		return true;
	}

	static bool CompareStat(LoggerWithWriter& logger, const TString& path)
	{
		struct Result
		{
			FileBasicInformation basic;
			FileInformation info;
			u64 existsSize = 0;
			u64 existsTime = 0;
			u32 existsAttributes = 0;
			u32 attributes = 0;
			u32 basicError = 0;
			u32 infoError = 0;
			u32 attributesError = 0;
			u32 existsError = 0;
			bool basicRes = false;
			bool infoRes = false;
			bool existsRes = false;
		};
		Result r[2];
		for (u32 i = 0; i != 2; ++i)
		{
			WineFs_SetEnabled(i == 1);
			Result& o = r[i];
			o.basicRes = GetFileBasicInformation(o.basic, logger, path.c_str(), false);
			o.basicError = o.basicRes ? 0 : GetLastError();
			o.infoRes = GetFileInformation(o.info, logger, ToView(path.c_str()));
			o.infoError = o.infoRes ? 0 : GetLastError();
			o.attributes = GetFileAttributesW(path.c_str());
			o.attributesError = o.attributes != INVALID_FILE_ATTRIBUTES ? 0 : GetLastError();
			o.existsRes = FileExists(logger, path.c_str(), &o.existsSize, &o.existsAttributes, &o.existsTime);
			o.existsError = o.existsRes ? 0 : GetLastError();
		}
		Result& w = r[0];
		Result& d = r[1];
		// GetFileBasicInformation on the wine path uses NtQueryFullAttributesFile, which does not set the last error
		CHECK_TRUEF(w.infoError == d.infoError && w.attributesError == d.attributesError && w.existsError == d.existsError,
			TC("%s: last errors wine (info %u attributes %u exists %u) direct (info %u attributes %u exists %u)"), path.c_str(),
			w.infoError, w.attributesError, w.existsError, d.infoError, d.attributesError, d.existsError);
		CHECK_TRUEF(w.basicRes == d.basicRes && (!w.basicRes || (w.basic.attributes == d.basic.attributes && w.basic.lastWriteTime == d.basic.lastWriteTime && w.basic.size == d.basic.size)),
			TC("%s: GetFileBasicInformation wine (%u attr 0x%x time %llu size %llu) direct (%u attr 0x%x time %llu size %llu)"), path.c_str(),
			w.basicRes, w.basic.attributes, w.basic.lastWriteTime, w.basic.size, d.basicRes, d.basic.attributes, d.basic.lastWriteTime, d.basic.size);
		CHECK_TRUEF(w.infoRes == d.infoRes && (!w.infoRes || (w.info.attributes == d.info.attributes && w.info.lastWriteTime == d.info.lastWriteTime && w.info.size == d.info.size && w.info.index == d.info.index && w.info.volumeSerialNumber == d.info.volumeSerialNumber)),
			TC("%s: GetFileInformation wine (%u attr 0x%x time %llu size %llu index %llu serial %u) direct (%u attr 0x%x time %llu size %llu index %llu serial %u)"), path.c_str(),
			w.infoRes, w.info.attributes, w.info.lastWriteTime, w.info.size, w.info.index, w.info.volumeSerialNumber, d.infoRes, d.info.attributes, d.info.lastWriteTime, d.info.size, d.info.index, d.info.volumeSerialNumber);
		CHECK_TRUEF(w.attributes == d.attributes, TC("%s: GetFileAttributesW wine 0x%x direct 0x%x"), path.c_str(), w.attributes, d.attributes);
		CHECK_TRUEF(w.existsRes == d.existsRes && (!w.existsRes || (w.existsSize == d.existsSize && w.existsAttributes == d.existsAttributes && w.existsTime == d.existsTime)),
			TC("%s: FileExists wine (%u attr 0x%x time %llu size %llu) direct (%u attr 0x%x time %llu size %llu)"), path.c_str(),
			w.existsRes, w.existsAttributes, w.existsTime, w.existsSize, d.existsRes, d.existsAttributes, d.existsTime, d.existsSize);
		return true;
	}

	static bool GetEngineDir(LoggerWithWriter& logger, StringBufferBase& out)
	{
		CHECK_TRUE(GetDirectoryOfCurrentModule(logger, out));
		const tchar* binaries = TStrstr(out.data, TC("\\Binaries\\"));
		CHECK_TRUEF(binaries, TC("Unexpected module directory %s"), out.data);
		out.Resize(u64(binaries - out.data));
		return true;
	}

	static bool CreateWineFsFixture(LoggerWithWriter& logger, StringBufferBase& outDir, const StringBufferBase& testRootDir)
	{
		outDir.Append(testRootDir).Append(TCV("WineFs"));
		StringBuffer<> path;
		path.Append(outDir).Append(TCV("\\readonly.txt"));
		SetFileAttributesW(path.data, FILE_ATTRIBUTE_NORMAL); // Left over from a previous run
		DeleteAllFiles(logger, outDir.data);
		CHECK_TRUE(CreateDirectoryW(outDir.data));
		StringView dir(outDir);
		for (const tchar* name : { TC("normal.txt"), TC("readonly.txt"), TC("hidden.txt"), TC("system.txt"), TC(".dotfile"), TC("with space.txt"), TC("unicode_\u00e5\u00e4\u00f6.txt"), TC("sub\\inner.txt") })
			CHECK_TRUE(CreateTestFile(logger, dir, ToView(name), TCV("content")));
		path.Clear().Append(outDir).Append(TCV("\\emptydir"));
		CHECK_TRUE(CreateDirectoryW(path.data));
		path.Clear().Append(outDir).Append(TCV("\\readonly.txt"));
		CHECK_TRUE(SetFileAttributesW(path.data, FILE_ATTRIBUTE_READONLY));
		path.Clear().Append(outDir).Append(TCV("\\hidden.txt"));
		CHECK_TRUE(SetFileAttributesW(path.data, FILE_ATTRIBUTE_HIDDEN)); // Stored by wine in the user.DOSATTRIB xattr
		path.Clear().Append(outDir).Append(TCV("\\system.txt"));
		CHECK_TRUE(SetFileAttributesW(path.data, FILE_ATTRIBUTE_SYSTEM));
		return true;
	}

	static bool RunWineFsTest(LoggerWithWriter& logger, const Function<bool()>& func)
	{
		WineFs_SetEnabled(true);
		bool available = WineFs_IsEnabled();
		auto g = MakeGuard([]() { WineFs_ClearEnabledOverride(); });
		if (!available)
		{
			LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("Skipped, needs wine and a UbaWine.dll.so with file system exports"));
			return true;
		}
		return func();
	}

	UBA_TEST_IF(WineFs, TraverseDirMatchesWine, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> fixture;
				CHECK_TRUE(CreateWineFsFixture(logger, fixture, testRootDir));
				StringBuffer<> engineDir;
				CHECK_TRUE(GetEngineDir(logger, engineDir));

				WineFsCompareContext context;
				CHECK_TRUE(CompareDir(logger, fixture, 4, context));
				CHECK_TRUE(CompareDir(logger, StringBuffer<>(engineDir).Append(TCV("\\Source\\Programs\\UnrealBuildAccelerator")), 16, context));
				CHECK_TRUE(CompareDir(logger, StringBuffer<>(engineDir).Append(TCV("\\Source\\Runtime\\Core")), 16, context));
				CHECK_TRUE(CompareDir(logger, TCV("C:\\windows\\system32"), 0, context));
				CHECK_TRUE(CompareDir(logger, TCV("Z:\\mnt"), 0, context)); // Mount points are reported as reparse points
				StringBuffer<> lowerDir(engineDir);
				lowerDir.Append(TCV("\\Source\\Programs\\UnrealBuildAccelerator\\Common")).MakeLower(); // Directory paths from detoured processes are lowercase
				CHECK_TRUE(CompareDir(logger, lowerDir, 1, context));
				CHECK_TRUE(CompareDir(logger, StringBuffer<>(fixture).Append(TCV("\\SUB")), 0, context));
				CHECK_TRUE(CompareDir(logger, StringBuffer<>(fixture).Append(TCV("\\missing")), 0, context));
				CHECK_TRUE(CompareDir(logger, StringBuffer<>(fixture).Append(TCV("\\missing\\missing")), 0, context));
				if (!(GetLogicalDrives() & (1 << ('E' - 'A')))) // Drive without mapping, absolute paths from other machines in libs and pdbs end up here
					for (const tchar* dir : { TC("e:\\"), TC("E:\\foo"), TC("e:\\Foo\\bar") })
						CHECK_TRUE(CompareDir(logger, ToView(dir), 0, context));
				LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("%u directories compared, %u listed directly"), context.dirCount, context.directDirCount);
				CHECK_TRUEF(context.directDirCount * 10 >= context.dirCount * 9, TC("Too few directories listed directly (%u of %u)"), context.directDirCount, context.dirCount);
				return true;
			});
	}

	UBA_TEST_IF(WineFs, StatMatchesWine, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> fixture;
				CHECK_TRUE(CreateWineFsFixture(logger, fixture, testRootDir));
				StringBuffer<> engineDir;
				CHECK_TRUE(GetEngineDir(logger, engineDir));

				WineFsCompareContext context;
				CHECK_TRUE(CompareDir(logger, fixture, 4, context));
				CHECK_TRUE(CompareDir(logger, StringBuffer<>(engineDir).Append(TCV("\\Source\\Programs\\UnrealBuildAccelerator\\Common")), 4, context));
				context.paths.push_back(fixture.ToString());
				context.paths.push_back(StringBuffer<>(fixture).Append(TCV("\\NORMAL.TXT")).ToString()); // Wrong case is resolved like wine
				context.paths.push_back(StringBuffer<>(fixture).Append(TCV("\\SUB\\Inner.Txt")).ToString());
				context.paths.push_back(StringBuffer<>(fixture).Append(TCV("\\sub\\missing.txt")).ToString());
				context.paths.push_back(StringBuffer<>(fixture).Append(TCV("\\normal.txt\\missing.txt")).ToString()); // File used as directory
				context.paths.push_back(StringBuffer<>(engineDir).Append(TCV("\\SOURCE\\programs\\unrealbuildaccelerator\\common\\private\\ubafile.cpp")).ToString());
				context.paths.push_back(StringBuffer<>(engineDir).Append(TCV("\\source\\PROGRAMS\\missingdir\\file.cpp")).ToString());
				context.paths.push_back(StringBuffer<>(fixture).Append(TCV("\\missing.txt")).ToString());
				context.paths.push_back(StringBuffer<>(fixture).Append(TCV("\\missingdir\\missing.txt")).ToString());
				context.paths.push_back(TC("C:\\"));
				context.paths.push_back(TC("C:\\windows"));
				context.paths.push_back(TC("Z:\\"));
				context.paths.push_back(TC("Z:\\mnt\\data"));
				context.paths.push_back(TC("Z:\\proc"));
				if (!(GetLogicalDrives() & (1 << ('E' - 'A'))))
					for (const tchar* path : { TC("E:\\"), TC("e:\\foo"), TC("E:\\foo\\bar.h"), TC("\\\\?\\e:\\Foo\\Bar\\baz.cpp") })
						context.paths.push_back(path);

				u64 directBefore = WineFs_GetStats().direct;
				for (auto& path : context.paths)
					if (!CompareStat(logger, path))
						return false;
				LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("%llu paths compared, %llu direct stat calls"), u64(context.paths.size()), WineFs_GetStats().direct - directBefore);
				return true;
			});
	}

	UBA_TEST_IF(WineFs, Benchmark, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> engineDir;
				CHECK_TRUE(GetEngineDir(logger, engineDir));
				StringBuffer<> root(engineDir);
				root.Append(TCV("\\Source\\Programs"));

				Vector<TString> files;
				Function<void(StringView)> traverse = [&](StringView dir)
					{
						TraverseDir(logger, dir, [&](const DirectoryEntry& e)
							{
								StringBuffer<> child(dir);
								child.EnsureEndsWithSlash().Append(e.name, e.nameLen);
								if (IsDirectory(e.attributes))
									traverse(child);
								else
									files.push_back(child.ToString());
							});
					};

				u64 traverseTime[2];
				u64 statTime[2];
				u64 fileCount[2];
				for (u32 i = 0; i != 2; ++i)
				{
					WineFs_SetEnabled(i == 1);
					files.clear();
					u64 start = GetTime();
					traverse(root);
					traverseTime[i] = GetTime() - start;
					fileCount[i] = files.size();

					start = GetTime();
					for (auto& file : files)
					{
						FileBasicInformation info;
						GetFileBasicInformation(info, logger, file.c_str(), false);
					}
					statTime[i] = GetTime() - start;
				}
				CHECK_TRUEF(fileCount[0] == fileCount[1], TC("Found %llu files through wine and %llu directly"), fileCount[0], fileCount[1]);
				LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("TraverseDir of %s (%llu files): wine %s, direct %s"), root.data, fileCount[0], TimeToText(traverseTime[0]).str, TimeToText(traverseTime[1]).str);
				LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("GetFileBasicInformation on all files: wine %s, direct %s"), TimeToText(statTime[0]).str, TimeToText(statTime[1]).str);
				return true;
			});
	}

	static bool CreateWithFlags(LoggerWithWriter& logger, const tchar* path, u32 createDisp, u32 attributes, bool& outDirect)
	{
		u64 directBefore = WineFs_GetStats().direct;
		FileHandle h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, createDisp, attributes);
		outDirect = WineFs_GetStats().direct != directBefore;
		if (h == InvalidFileHandle)
			return false;
		CHECK_TRUE(WriteFile(logger, path, h, "content", 7));
		CHECK_TRUE(CloseFile(path, h));
		return true;
	}

	UBA_TEST_IF(WineFs, CreateMatchesWine, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> root;
				root.Append(testRootDir).Append(TCV("WineFsCreate"));
				WineFs_SetEnabled(false);
				DeleteAllFiles(logger, root.data);
				CHECK_TRUE(CreateDirectoryW(root.data));

				struct Case { const tchar* name; u32 disp; u32 attributes; bool expectDirect; };
				Case cases[] =
				{
					{ TC("normal.txt"), CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, true },
					{ TC("hidden.txt"), CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, true },
					{ TC("system.txt"), CREATE_ALWAYS, FILE_ATTRIBUTE_SYSTEM, true },
					{ TC("readonly.txt"), CREATE_ALWAYS, FILE_ATTRIBUTE_READONLY, true },
					{ TC(".dotfile"), CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, true },
					{ TC("createnew.txt"), CREATE_NEW, FILE_ATTRIBUTE_NORMAL, true },
					{ TC("unicode_\u00e5.txt"), CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, false }, // Non ascii can't be checked for case variants
				};

				for (u32 i = 0; i != 2; ++i)
				{
					bool direct = i == 1;
					StringBuffer<> dir(root);
					dir.Append(direct ? TCV("\\direct") : TCV("\\wine"));
					WineFs_SetEnabled(false);
					CHECK_TRUE(CreateDirectoryW(dir.data));
					WineFs_SetEnabled(direct);
					for (auto& c : cases)
					{
						StringBuffer<> path(dir);
						path.Append('\\').Append(c.name);
						bool usedDirect;
						CHECK_TRUEF(CreateWithFlags(logger, path.data, c.disp, c.attributes, usedDirect), TC("Failed to create %s"), path.data);
						CHECK_TRUEF(usedDirect == (direct && c.expectDirect), TC("%s was %screated directly"), path.data, usedDirect ? TC("") : TC("not "));
					}

					// Overwriting and wrong casing of existing files
					StringBuffer<> path(dir);
					path.Append(TCV("\\Variant.txt"));
					bool usedDirect;
					CHECK_TRUE(CreateWithFlags(logger, path.data, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, usedDirect));
					CHECK_TRUE(CreateWithFlags(logger, path.data, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, usedDirect));
					CHECK_TRUEF(usedDirect == direct, TC("Overwrite of %s was %sdirect"), path.data, usedDirect ? TC("") : TC("not "));
					path.Clear().Append(dir).Append(TCV("\\VARIANT.TXT"));
					CHECK_TRUE(CreateWithFlags(logger, path.data, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, usedDirect));
					CHECK_TRUEF(usedDirect == direct, TC("Wrong case create of %s was %sdirect"), path.data, usedDirect ? TC("") : TC("not ")); // Overwrites Variant.txt, compared below
					path.Clear().Append(dir).Append(TCV("\\MISSINGDIR\\file.txt"));
					CHECK_TRUEF(CreateFileW(path.data, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL) == InvalidFileHandle && GetLastError() == ERROR_PATH_NOT_FOUND, TC("Create in missing directory must fail with ERROR_PATH_NOT_FOUND"));
					path.Clear().Append(dir).Append(TCV("\\createnew.txt"));
					CHECK_TRUEF(CreateFileW(path.data, GENERIC_WRITE, FILE_SHARE_READ, CREATE_NEW, FILE_ATTRIBUTE_NORMAL) == InvalidFileHandle && GetLastError() == ERROR_FILE_EXISTS, TC("CREATE_NEW of existing file must fail with ERROR_FILE_EXISTS"));
				}

				// Compare everything through wine
				WineFsTestDir wine;
				WineFsTestDir direct;
				CollectDir(logger, StringBuffer<>(root).Append(TCV("\\wine")), false, wine);
				CollectDir(logger, StringBuffer<>(root).Append(TCV("\\direct")), false, direct);
				CHECK_TRUEF(wine.entries.size() == direct.entries.size(), TC("%llu files created through wine, %llu direct"), u64(wine.entries.size()), u64(direct.entries.size()));
				for (auto& kv : wine.entries)
				{
					auto findIt = direct.entries.find(kv.first);
					CHECK_TRUEF(findIt != direct.entries.end(), TC("%s missing from direct"), kv.first.c_str());
					CHECK_TRUEF(kv.second.attributes == findIt->second.attributes && kv.second.size == findIt->second.size,
						TC("%s: wine (attr 0x%x size %llu) direct (attr 0x%x size %llu)"), kv.first.c_str(), kv.second.attributes, kv.second.size, findIt->second.attributes, findIt->second.size);
				}

				for (auto& c : cases) // So the next run can delete the files
					if (c.attributes == FILE_ATTRIBUTE_READONLY)
						for (const tchar* sub : { TC("\\wine\\"), TC("\\direct\\") })
							SetFileAttributesW(StringBuffer<>(root).Append(sub).Append(c.name).data, FILE_ATTRIBUTE_NORMAL);
				return true;
			});
	}

	UBA_TEST_IF(WineFs, HandleFunctions, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> root;
				root.Append(testRootDir).Append(TCV("WineFsHandle"));
				WineFs_SetEnabled(false);
				DeleteAllFiles(logger, root.data);
				CHECK_TRUE(CreateDirectoryW(root.data));
				StringBuffer<> path(root);
				path.Append(TCV("\\file.bin"));

				WineFs_SetEnabled(true);
				FileHandle h = CreateFileW(path.data, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, DefaultAttributes());
				CHECK_TRUEF(IsWineFd(h), TC("Expected a direct handle"));
				u8 data[10000];
				for (u32 i = 0; i != sizeof(data); ++i)
					data[i] = u8(i * 7);
				CHECK_TRUE(WriteFile(logger, path.data, h, data, sizeof(data)));
				u64 size = 0;
				CHECK_TRUE(GetFileSizeEx(size, h));
				CHECK_TRUE(size == sizeof(data));
				CHECK_TRUE(SetFilePointer(logger, path.data, h, 100));
				u8 readBack[50];
				CHECK_TRUE(ReadFile(logger, path.data, h, readBack, sizeof(readBack)));
				CHECK_TRUE(memcmp(readBack, data + 100, sizeof(readBack)) == 0);
				CHECK_TRUE(SetEndOfFile(logger, path.data, h, 5000));
				u64 writeTime = 133000000000000000ull + 1234567;
				CHECK_TRUE(SetFileLastWriteTime(h, writeTime));

				FileInformation direct;
				CHECK_TRUE(GetFileInformationByHandle(direct, logger, path.data, h));
				FileBasicInformation directBasic;
				CHECK_TRUE(GetFileBasicInformationByHandle(directBasic, logger, path.data, h));
				u64 directTime;
				CHECK_TRUE(GetFileLastWriteTime(directTime, h));
				CHECK_TRUE(CloseFile(path.data, h));

				// Same file seen through wine
				WineFs_SetEnabled(false);
				h = CreateFileW(path.data, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes());
				CHECK_TRUE(h != InvalidFileHandle && !IsWineFd(h));
				FileInformation wine;
				CHECK_TRUE(GetFileInformationByHandle(wine, logger, path.data, h));
				CHECK_TRUEF(wine.attributes == direct.attributes && wine.size == direct.size && wine.index == direct.index && wine.volumeSerialNumber == direct.volumeSerialNumber && wine.lastWriteTime == direct.lastWriteTime,
					TC("GetFileInformationByHandle wine (attr 0x%x size %llu index %llu serial %u time %llu) direct (attr 0x%x size %llu index %llu serial %u time %llu)"),
					wine.attributes, wine.size, wine.index, wine.volumeSerialNumber, wine.lastWriteTime, direct.attributes, direct.size, direct.index, direct.volumeSerialNumber, direct.lastWriteTime);
				CHECK_TRUE(directBasic.attributes == wine.attributes && directBasic.size == wine.size && directBasic.lastWriteTime == wine.lastWriteTime);
				CHECK_TRUEF(wine.lastWriteTime == writeTime && directTime == writeTime, TC("Write time %llu, wine %llu, direct %llu"), writeTime, wine.lastWriteTime, directTime);
				u8 wineRead[5000];
				CHECK_TRUE(ReadFile(logger, path.data, h, wineRead, sizeof(wineRead)));
				CHECK_TRUE(memcmp(wineRead, data, sizeof(wineRead)) == 0);
				CHECK_TRUE(CloseFile(path.data, h));

				// Wrong case and missing files
				WineFs_SetEnabled(true);
				StringBuffer<> wrongCase(root);
				wrongCase.Append(TCV("\\FILE.BIN"));
				h = CreateFileW(wrongCase.data, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes());
				CHECK_TRUEF(IsWineFd(h), TC("Wrong case open of existing file should be direct"));
				CHECK_TRUE(CloseFile(wrongCase.data, h));
				wrongCase.Clear().Append(root).Append(TCV("\\missing.bin"));
				CHECK_TRUE(CreateFileW(wrongCase.data, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes()) == InvalidFileHandle && GetLastError() == ERROR_FILE_NOT_FOUND);
				wrongCase.Clear().Append(root).Append(TCV("\\missing\\missing.bin"));
				CHECK_TRUE(CreateFileW(wrongCase.data, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes()) == InvalidFileHandle && GetLastError() == ERROR_PATH_NOT_FOUND);
				if (!(GetLogicalDrives() & (1 << ('E' - 'A')))) // Drive without mapping, same errors as wine
				{
					CHECK_TRUE(CreateFileW(TC("E:\\foo.h"), GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes()) == InvalidFileHandle && GetLastError() == ERROR_FILE_NOT_FOUND);
					CHECK_TRUE(CreateFileW(TC("E:\\foo\\bar.h"), GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, DefaultAttributes()) == InvalidFileHandle && GetLastError() == ERROR_PATH_NOT_FOUND);
				}

				// Mapping a direct handle
				h = CreateFileW(path.data, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes());
				CHECK_TRUE(IsWineFd(h));
				FileMappingHandle mapping = FileMapping_CreateFromFile(logger, h, PAGE_READONLY, 5000, path.data);
				CHECK_TRUEF(mapping.IsValid() && IsWineFdMapping(mapping), TC("Failed to map direct handle (%s)"), LastErrorToText().data);
				u8* mem = FileMapping_Map(logger, mapping, FILE_MAP_READ, 0, 5000);
				CHECK_TRUE(mem && memcmp(mem, data, 5000) == 0);
				CHECK_TRUE(FileMapping_Close(logger, mapping, path.data));
				CHECK_TRUE(CloseFile(path.data, h));
				CHECK_TRUE(memcmp(mem, data, 5000) == 0); // Views outlive the mapping and file, like on windows (async unmaps rely on it)
				CHECK_TRUE(FileMapping_Unmap(logger, mem, 5000, path.data));

				// Writable mappings grow the file like CreateFileMapping does
				StringBuffer<> path2(root);
				path2.Append(TCV("\\mapped.bin"));
				h = CreateFileW(path2.data, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, DefaultAttributes());
				CHECK_TRUE(IsWineFd(h));
				mapping = FileMapping_CreateFromFile(logger, h, PAGE_READWRITE, 100000, path2.data);
				CHECK_TRUE(mapping.IsValid());
				mem = FileMapping_Map(logger, mapping, FILE_MAP_WRITE, 0, 100000);
				CHECK_TRUE(mem);
				memset(mem, 'q', 100000);
				CHECK_TRUE(FileMapping_Unmap(logger, mem, 100000, path2.data));
				CHECK_TRUE(FileMapping_Close(logger, mapping, path2.data));
				CHECK_TRUE(CloseFile(path2.data, h));
				WineFs_SetEnabled(false);
				u64 mappedSize = 0;
				CHECK_TRUE(FileExists(logger, path2.data, &mappedSize) && mappedSize == 100000);
				WineFs_SetEnabled(true);

				// Exclusive opens and overlapped io are left to wine
				h = CreateFileW(path.data, GENERIC_READ, 0, OPEN_EXISTING, DefaultAttributes());
				CHECK_TRUE(h != InvalidFileHandle && !IsWineFd(h));
				CHECK_TRUE(CloseFile(path.data, h));
				h = CreateFileW(path.data, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, DefaultAttributes() | FILE_FLAG_OVERLAPPED);
				CHECK_TRUE(h != InvalidFileHandle && !IsWineFd(h));
				CHECK_TRUE(CloseFile(path.data, h));
				return true;
			});
	}

	UBA_TEST_IF(WineFs, FileAccessor, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> root;
				root.Append(testRootDir).Append(TCV("WineFsAccessor"));
				WineFs_SetEnabled(false);
				DeleteAllFiles(logger, root.data);
				CHECK_TRUE(CreateDirectoryW(root.data));
				StringBuffer<> tempDir(root);
				tempDir.Append(TCV("\\temp"));
				CHECK_TRUE(CreateDirectoryW(tempDir.data));
				tempDir.Append('\\');
				WineFs_SetEnabled(true);

				auto countFiles = [&](const tchar* dir) { u32 count = 0; TraverseDir(logger, ToView(dir), [&](const DirectoryEntry&) { ++count; }); return count; };

				u8 data[3000];
				for (u32 i = 0; i != sizeof(data); ++i)
					data[i] = u8(i * 13);

				for (u32 i = 0; i != 4; ++i)
				{
					bool useTemp = (i & 1) != 0;
					bool memoryWrite = (i & 2) != 0;
					StringBuffer<> path(root);
					path.Append(TCV("\\out")).AppendValue(i).Append(TCV(".bin"));
					{
						FileAccessor fa(logger, path.data);
						if (memoryWrite)
						{
							CHECK_TRUE(fa.CreateMemoryWrite(false, DefaultAttributes(), sizeof(data), useTemp ? tempDir.data : nullptr));
							memcpy(fa.GetData(), data, sizeof(data));
						}
						else
						{
							CHECK_TRUE(fa.CreateWrite(false, DefaultAttributes(), sizeof(data), useTemp ? tempDir.data : nullptr));
							CHECK_TRUE(fa.Write(data, sizeof(data)));
						}
						CHECK_TRUE(IsWineFd(fa.GetHandle()));
						u64 lastWriteTime = 0;
						CHECK_TRUE(fa.Close(&lastWriteTime));
						CHECK_TRUE(lastWriteTime != 0);
					}
					WineFs_SetEnabled(false); // Verify through wine
					FileAccessor fa(logger, path.data);
					CHECK_TRUE(fa.OpenMemoryRead());
					CHECK_TRUEF(fa.GetSize() == sizeof(data) && memcmp(fa.GetData(), data, sizeof(data)) == 0, TC("Content mismatch in %s"), path.data);
					CHECK_TRUE(fa.Close());
					WineFs_SetEnabled(true);
				}
				CHECK_TRUEF(countFiles(tempDir.data) == 0, TC("Temporary files left behind"));

				// Not closed means failure, the file must not be left behind
				for (u32 i = 0; i != 2; ++i)
				{
					StringBuffer<> path(root);
					path.Append(TCV("\\failed")).AppendValue(i).Append(TCV(".bin"));
					{
						FileAccessor fa(logger, path.data);
						CHECK_TRUE(fa.CreateWrite(false, DefaultAttributes(), sizeof(data), i ? tempDir.data : nullptr));
						CHECK_TRUE(fa.Write(data, sizeof(data)));
					}
					CHECK_TRUEF(!FileExists(logger, path.data), TC("%s left behind after failed write"), path.data);
				}
				CHECK_TRUEF(countFiles(tempDir.data) == 0, TC("Temporary files left behind"));

				// Overwriting existing files replaces them, without leaving anything behind
				for (u32 i = 0; i != 4; ++i)
				{
					StringBuffer<> path(root);
					path.Append(TCV("\\out")).AppendValue(i).Append(TCV(".bin"));
					{
						FileAccessor fa(logger, path.data);
						CHECK_TRUE(fa.CreateWrite(false, DefaultAttributes(), 3, (i & 1) ? tempDir.data : nullptr));
						CHECK_TRUE(fa.Write("new", 3));
						CHECK_TRUE(fa.Close());
					}
					FileAccessor fa(logger, path.data);
					CHECK_TRUE(fa.OpenMemoryRead());
					CHECK_TRUEF(fa.GetSize() == 3 && memcmp(fa.GetData(), "new", 3) == 0, TC("Overwrite of %s failed"), path.data);
					CHECK_TRUE(fa.Close());
				}
				CHECK_TRUEF(countFiles(root.data) == 5, TC("Expected 4 files and the temp dir in %s, found %u"), root.data, countFiles(root.data)); // No .ubatmp files

				// Reading through a direct mapping
				StringBuffer<> path(root);
				path.Append(TCV("\\out0.bin"));
				FileAccessor fa(logger, path.data);
				CHECK_TRUE(fa.OpenMemoryRead());
				CHECK_TRUE(IsWineFd(fa.GetHandle()));
				CHECK_TRUE(fa.GetSize() == 3 && memcmp(fa.GetData(), "new", 3) == 0);
				return fa.Close();
			});
	}

	UBA_TEST_IF(WineFs, FileBenchmark, IsWindows)
	{
		return RunWineFsTest(logger, [&]()
			{
				StringBuffer<> root;
				root.Append(testRootDir).Append(TCV("WineFsBench"));
				constexpr u32 FileCount = 2000;
				u8 data[4096];
				memset(data, 'x', sizeof(data));
				u64 writeTime[2];
				u64 readTime[2];
				for (u32 i = 0; i != 2; ++i)
				{
					WineFs_SetEnabled(false);
					DeleteAllFiles(logger, root.data);
					CHECK_TRUE(CreateDirectoryW(root.data));
					StringBuffer<> tempDir(root);
					tempDir.Append(TCV("\\temp"));
					CHECK_TRUE(CreateDirectoryW(tempDir.data));
					tempDir.Append('\\');
					WineFs_SetEnabled(i == 1);

					u64 start = GetTime();
					for (u32 j = 0; j != FileCount; ++j)
					{
						StringBuffer<> path(root);
						path.Append(TCV("\\f")).AppendValue(j);
						FileAccessor fa(logger, path.data);
						CHECK_TRUE(fa.CreateWrite(false, DefaultAttributes(), sizeof(data), tempDir.data));
						CHECK_TRUE(fa.Write(data, sizeof(data)));
						CHECK_TRUE(fa.Close());
					}
					writeTime[i] = GetTime() - start;

					start = GetTime();
					for (u32 j = 0; j != FileCount; ++j)
					{
						StringBuffer<> path(root);
						path.Append(TCV("\\f")).AppendValue(j);
						FileHandle h;
						CHECK_TRUE(OpenFileSequentialRead(logger, path.data, h));
						u64 size;
						CHECK_TRUE(GetFileSizeEx(size, h));
						CHECK_TRUE(ReadFile(logger, path.data, h, data, size));
						CHECK_TRUE(CloseFile(path.data, h));
					}
					readTime[i] = GetTime() - start;
				}
				LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("Write %u files with FileAccessor: wine %s, direct %s"), FileCount, TimeToText(writeTime[0]).str, TimeToText(writeTime[1]).str);
				LoggerWithWriter(g_consoleLogWriter, TC("    ")).Info(TC("Open + size + read + close %u files: wine %s, direct %s"), FileCount, TimeToText(readTime[0]).str, TimeToText(readTime[1]).str);
				return true;
			});
	}
#endif
}
