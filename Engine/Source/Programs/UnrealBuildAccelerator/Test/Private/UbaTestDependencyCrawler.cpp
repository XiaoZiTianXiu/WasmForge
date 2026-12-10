// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaDependencyCrawler.h"
#include "UbaDirectoryIterator.h"
#include "UbaLogger.h"
#include "UbaTest.h"

UBA_DEFINE_TEST_GROUP(DependencyCrawler, 90)

namespace uba
{
	UBA_TEST(DependencyCrawler, CommandLineRsp)
	{
		WorkManagerImpl workManager(4);
		DependencyCrawler crawler(logger, workManager);

		Vector<TString> testedFiles;
		Futex testedFilesLock;
		crawler.Init(
			[&](const StringView& fileName, u32&)
				{
					SCOPED_FUTEX(testedFilesLock, lock);
					testedFiles.push_back(fileName.ToString());
					return false;
				},
			[](const StringView& path, const DependencyCrawler::FileFunc& fileFunc)
				{
					StringBuffer<> workSuffix(TCV("work/"));
					workSuffix.FixPathSeparators();
					if (path.EndsWith(workSuffix))
						fileFunc(CaseInsensitiveFs ? TCV("runtime") : TCV("Runtime"), true);
				});

		#if PLATFORM_WINDOWS
		const tchar* commandLine = TC("-before value @\"D:/work/main rsp.rsp\" -after value");
		const tchar* workDir = TC("D:/work");
		const char mainRsp[] =
			"@\"D:/work/shared.rsp\"\n"
			"/FI\"D:/work/Definitions.h\"\n"
			"/TP /GR- /std:c++23preview\n"
			"\"D:/work/source.cpp\"\n"
			"/clang:-MD /clang:-MF\"D:/work/source.d\"\n"
			"-Xiwyu --write_json_path=\"D:/work/source.wio\"\n";
		const char sharedRsp[] =
			"/I \".\"\n"
			"/imsvc \"D:/work/system-include\"\n";
		#else
		const tchar* commandLine = TC("-before value @\"/work/main rsp.rsp\" -after value");
		const tchar* workDir = TC("/work");
		const char mainRsp[] =
			"@\"/work/shared.rsp\"\n"
			"-include \"/work/Definitions.h\"\n"
			"-x c++ -fno-rtti -std=c++23\n"
			"\"/work/source.cpp\"\n"
			"-MD -MF\"/work/source.d\"\n"
			"-Xiwyu --write_json_path=\"/work/source.wio\"\n";
		const char sharedRsp[] =
			"-I \".\"\n"
			"-isystem \"/work/system-include\"\n";
		#endif
		const char sourceFile[] =
			"#include \"Runtime/Core/Public/Misc/ILifeCycle.h\"\n";

		Vector<TString> accessedFiles;
		Futex accessedFilesLock;
		const char emptyFile[] = "";
		auto CreateFileFunc = [&](TrackWorkScope&, const StringView& fileName, const DependencyCrawler::AccessFileFunc& func, bool&)
			{
				{
					SCOPED_FUTEX(accessedFilesLock, lock);
					accessedFiles.push_back(fileName.ToString());
				}
				if (fileName.EndsWith(TCV("main rsp.rsp")))
					return func(mainRsp, sizeof(mainRsp) - 1);
				if (fileName.EndsWith(TCV("shared.rsp")))
					return func(sharedRsp, sizeof(sharedRsp) - 1);
				if (fileName.EndsWith(TCV("source.cpp")))
					return func(sourceFile, sizeof(sourceFile) - 1);
				return func(emptyFile, 0);
			};

		CHECK_TRUE(crawler.AddRsp(
			commandLine,
			workDir,
			CreateFileFunc,
			[](StringBufferBase&) { return true; },
			TC("include-what-you-use.exe"),
			DependencyCrawlerType_ClangCompiler,
			0));
		CHECK_TRUE(workManager.FlushWork());

		auto CountAccessesEndingWith = [&](const StringView& suffix)
			{
				StringBuffer<> fixedSuffix(suffix);
				fixedSuffix.FixPathSeparators();
				if (CaseInsensitiveFs)
					fixedSuffix.MakeLower();
				u32 count = 0;
				for (const TString& file : accessedFiles)
					count += StringView(file).EndsWith(fixedSuffix, false);
				return count;
			};

		CHECK_TRUE(CountAccessesEndingWith(TCV("main rsp.rsp")) == 1);
		CHECK_TRUE(CountAccessesEndingWith(TCV("shared.rsp")) == 1);
		CHECK_TRUE(CountAccessesEndingWith(TCV("Definitions.h")) == 1);
		CHECK_TRUE(CountAccessesEndingWith(TCV("source.cpp")) == 1);
		CHECK_TRUE(accessedFiles.size() == 4);
		CHECK_TRUE(CountAccessesEndingWith(TCV("Runtime/Core/Public/Misc/ILifeCycle.h")) == 0);
		StringBuffer<> engineSourceSuffix(TCV("work/Runtime/Core/Public/Misc/ILifeCycle.h"));
		engineSourceSuffix.FixPathSeparators();
		if (CaseInsensitiveFs)
			engineSourceSuffix.MakeLower();
		bool testedEngineSourceRoot = false;
		for (const TString& file : testedFiles)
			testedEngineSourceRoot |= StringView(file).EndsWith(engineSourceSuffix, false);
		CHECK_TRUE(testedEngineSourceRoot);
		return true;
	}

	UBA_TEST_DISABLED(DependencyCrawler, Basic, "hard coded paths in body")
	{
#if 0 // Commented out for now because of hard coded paths below

		WorkManagerImpl workManager(128);

		DependencyCrawler crawler(logger, workManager);

		auto CreateFileFunc = [&](TrackWorkScope& tracker, const StringView& fileName, const DependencyCrawler::AccessFileFunc& func)
			{
				FileAccessor fa(logger, fileName.data);
				CHECK_TRUE(fa.OpenMemoryRead());
				return func(fa.GetData(), fa.GetSize());
			};

		auto FileExistsFunc = [&](const StringView& fileName, u32& outAttr)
			{
				return FileExists(logger, fileName.data, nullptr, &outAttr);
			};

		auto TraverseFilesFunc = [&](const StringView& path, const DependencyCrawler::FileFunc& fileFunc)
			{
				TraverseDir(logger, path, [&](const DirectoryEntry& entry)
					{
						StringBuffer<> name;
						name.Append(entry.name, entry.nameLen);
						if (CaseInsensitiveFs)
							name.MakeLower();
						fileFunc(name, IsDirectory(entry.attributes));
					});

			};

		crawler.Init(FileExistsFunc, TraverseFilesFunc);

		const tchar app[] = TC("c:\\sdk\\AutoSDK\\HostWin64\\Win64\\LLVM\\18.1.8\\bin\\clang-cl.exe");

		//DependencyCrawlerType type = DependencyCrawlerType_MsvcCompiler;
		//const tchar rsp[] = TC("e:\\dev\\fn\\Engine\\Intermediate\\Build\\Win64\\x64\\BlankProgram\\Development\\Core\\Module.Core.1.cpp.obj.rsp");
		
		DependencyCrawlerType type = DependencyCrawlerType_MsvcCompiler;
		//const tchar rsp[] = TC("e:\\dev\\fn\\Engine\\Intermediate\\Build\\Linux\\x64\\BlankProgram\\Development\\Core\\Module.Core.1.cpp.o.rsp");
		//const tchar rsp[] = TC("e:\\temp\\response-22b46d.txt");
		//const tchar rsp[] = TC("e:\\temp\\MiMalloc.c.o.rsp");
		const tchar rsp[] = TC("e:\\dev\\fn\\Sandbox\\DevTools\\Clang\\Intermediate\\Build\\Win64\\x64\\ClangGame\\Debug\\InputCore\\Module.InputCore.cpp.obj.rsp");
		//const tchar rsp[] = TC("e:\\dev\\fn\\engine\\plugins\\experimental\\geometrycollectionplugin\\intermediate\\build\\win64\\x64\\unrealeditor\\development\\geometrycollectionnodes\\module.geometrycollectionnodes.3.cpp.obj.rsp");
		//const tchar rsp[] = TC("e:\\dev\\fn\\Engine\\Plugins\\Runtime\\MeshModelingToolset\\Intermediate\\Build\\Win64\\x64\\UnrealEditor\\Development\\ModelingComponents\\Module.ModelingComponents.3.cpp.obj.rsp");
		//const tchar rsp[] = TC("e:\\dev\\fn\\Engine\\Intermediate\\Build\\Win64\\x64\\UnrealEditor\\Development\\AnimGraphRuntime\\Module.AnimGraphRuntime.3.cpp.obj.rsp");

		crawler.Add(rsp, TC("e:\\dev\\fn\\Engine\\Source"), CreateFileFunc, [](StringBufferBase&)
			{
				return true;
			}, app, type, 10);

		workManager.FlushWork();
#endif
		return true;
	}
}
