// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaObjectFile.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaCompressedFileHeader.h"
#include "UbaFileAccessor.h"
#include "UbaObjectFileCoff.h"
#include "UbaObjectFileElf.h"
#include "UbaObjectFileImportLib.h"
#include "UbaObjectFileLLVMIR.h"
#include "UbaObjectFileMachO.h"
#include "UbaRadObj.h"
#include <oodle2.h>
#include <algorithm>

namespace uba
{
	namespace
	{
		struct RadObjHeaderForDiagnostics
		{
			u64 magic;
			u32 version;
			u32 headerSize;
			u64 rawSize;
			u32 segmentSize;
			u32 segmentCount;
			u64 directoryOffset;
			u64 dataOffset;
			u32 compressor;
			u32 flags;
			u64 reserved;
		};

		struct RadObjSegmentForDiagnostics
		{
			u64 fileOffset;
			u32 storedSize;
			u32 rawSize;
			u32 flags;
			u32 reserved;
		};

		static_assert(sizeof(RadObjHeaderForDiagnostics) == 64);
		static_assert(sizeof(RadObjSegmentForDiagnostics) == 24);

		template<typename Type>
		Type ReadUnaligned(const u8* data)
		{
			Type value;
			memcpy(&value, data, sizeof(value));
			return value;
		}

		void AppendBytePrefix(StringBufferBase& out, const u8* data, u64 dataSize)
		{
			u64 byteCount = Min<u64>(dataSize, 32);
			out.Appendf(TC("firstBytes[%llu]="), byteCount);
			for (u64 i = 0; i != byteCount; ++i)
			{
				if (i)
					out.Append(TC(" "));
				out.Appendf(TC("%02x"), u32(data[i]));
			}
			if (dataSize > byteCount)
				out.Append(TC(" ..."));

			out.Append(TC(" ascii=\""));
			for (u64 i = 0; i != byteCount; ++i)
			{
				u8 c = data[i];
				out.Append(tchar(c >= 32 && c < 127 ? c : '.'));
			}
			if (dataSize > byteCount)
				out.Append(TC("..."));
			out.Append(TC("\""));
		}

		void AppendCoffProbe(StringBufferBase& out, const u8* data, u64 dataSize)
		{
			if (dataSize < 20)
				return;

			u16 machine = ReadUnaligned<u16>(data);
			u16 sectionCount = ReadUnaligned<u16>(data + 2);
			u32 symbolTableOffset = ReadUnaligned<u32>(data + 8);
			u32 symbolCount = ReadUnaligned<u32>(data + 12);
			u16 optionalHeaderSize = ReadUnaligned<u16>(data + 16);
			u16 characteristics = ReadUnaligned<u16>(data + 18);
			out.Appendf(TC("; coffProbe: machine=0x%04x sections=%u symbols=%u symTable=%u optHeader=%u characteristics=0x%04x"),
				u32(machine), u32(sectionCount), symbolCount, symbolTableOffset, u32(optionalHeaderSize), u32(characteristics));

			u64 firstSectionOffset = 20 + u64(optionalHeaderSize);
			if (firstSectionOffset + 8 <= dataSize)
			{
				out.Append(TC(" firstSection=\""));
				for (u32 i = 0; i != 8; ++i)
				{
					u8 c = data[firstSectionOffset + i];
					if (!c)
						break;
					out.Append(tchar(c >= 32 && c < 127 ? c : '.'));
				}
				out.Append(TC("\""));
			}

			if (dataSize >= 56 && machine == 0 && sectionCount == 0xffff)
			{
				u16 bigObjVersion = ReadUnaligned<u16>(data + 4);
				u16 bigObjMachine = ReadUnaligned<u16>(data + 6);
				u32 bigObjSectionCount = ReadUnaligned<u32>(data + 40);
				u32 bigObjSymbolTableOffset = ReadUnaligned<u32>(data + 44);
				u32 bigObjSymbolCount = ReadUnaligned<u32>(data + 48);
				out.Appendf(TC("; bigObjProbe: version=%u machine=0x%04x sections=%u symbols=%u symTable=%u"),
					u32(bigObjVersion), u32(bigObjMachine), bigObjSectionCount, bigObjSymbolCount, bigObjSymbolTableOffset);
			}
		}

		void AppendObjectDataDiagnostics(StringBufferBase& out, const u8* data, u64 dataSize)
		{
			AppendBytePrefix(out, data, dataSize);
			if (dataSize >= sizeof(u32))
				out.Appendf(TC("; u32le0=0x%08x"), ReadUnaligned<u32>(data));
			if (dataSize >= sizeof(u64))
				out.Appendf(TC("; u64le0=0x%016llx"), ReadUnaligned<u64>(data));
			AppendCoffProbe(out, data, dataSize);
		}

		void AppendRadObjDiagnostics(StringBufferBase& out, const u8* data, u64 dataSize)
		{
			if (dataSize < sizeof(RadObjHeaderForDiagnostics))
			{
				out.Appendf(TC("radObjContainerSize=%llu, truncatedHeader"), dataSize);
				return;
			}

			RadObjHeaderForDiagnostics header = ReadUnaligned<RadObjHeaderForDiagnostics>(data);
			out.Appendf(TC("radObjContainerSize=%llu rawSize=%llu segmentSize=%u segments=%u flags=0x%08x compressor=%u dir=%llu data=%llu reserved=%llu"),
				dataSize, header.rawSize, header.segmentSize, header.segmentCount, header.flags, header.compressor,
				header.directoryOffset, header.dataOffset, header.reserved);

			u32 segmentCount = Min<u32>(header.segmentCount, 3);
			for (u32 segmentIndex = 0; segmentIndex != segmentCount; ++segmentIndex)
			{
				u64 segmentOffset = header.directoryOffset + u64(segmentIndex) * sizeof(RadObjSegmentForDiagnostics);
				if (segmentOffset + sizeof(RadObjSegmentForDiagnostics) > dataSize)
				{
					out.Appendf(TC(" segment%u=<out-of-bounds>"), segmentIndex);
					continue;
				}
				RadObjSegmentForDiagnostics segment = ReadUnaligned<RadObjSegmentForDiagnostics>(data + segmentOffset);
				out.Appendf(TC(" segment%u={fileOffset=%llu stored=%u raw=%u flags=0x%08x reserved=%u}"),
					segmentIndex, segment.fileOffset, segment.storedSize, segment.rawSize, segment.flags, segment.reserved);
			}
		}
	}

	u8 SymbolFileVersion = 4; // v4: data exports carry st_size + alignment (ELF copy relocations need both)

	ObjectFile* ObjectFile::OpenAndParse(Logger& logger, ObjectFileParseMode parseMode, const tchar* filename)
	{
		UBA_ASSERT(*filename);
		auto file = new FileAccessor(logger, filename);
		auto fileGuard = MakeGuard([&]() { delete file; });

		if (!file->OpenMemoryRead())
			return nullptr;

		ObjectFile* objectFile = Parse(logger, parseMode, file->GetData(), file->GetSize(), filename);
		if (!objectFile)
			return nullptr;

		fileGuard.Cancel();
		objectFile->m_file = file;
		return objectFile;
	}

	ObjectFile* ObjectFile::Parse(Logger& logger, ObjectFileParseMode parseMode, u8* data, u64 dataSize, const tchar* hint)
	{
		ObjectFile* objectFile = nullptr;
		u64 originalDataSize = dataSize;
		bool wasUbaCompressed = false;
		u64 ubaDecompressedSize = 0;
		bool wasRadObj = false;
		StringBuffer<1024> radObjDiagnostics;

		bool ownsData = false;
		if (dataSize >= sizeof(CompressedFileHeader) && ((CompressedFileHeader*)data)->IsValid())
		{
			wasUbaCompressed = true;
			if (dataSize < sizeof(CompressedFileHeader) + sizeof(u64))
			{
				logger.Error(TC("Compressed object file header is truncated (Size %llu) (%s)"), dataSize, hint);
				return nullptr;
			}

			u64 decompressedSize = *(u64*)(data + sizeof(CompressedFileHeader));
			ubaDecompressedSize = decompressedSize;
			u8* readPos = data + sizeof(CompressedFileHeader) + 8;
			u8* readEnd = data + dataSize;

			u8* decompressedData = (u8*)malloc(decompressedSize);
			if (!decompressedData)
			{
				logger.Error(TC("Failed to allocate %llu bytes while decompressing object file %s"), decompressedSize, hint);
				return nullptr;
			}
			auto decompressedDataGuard = MakeGuard([decompressedData]() { free(decompressedData); });
			u8* writePos = decompressedData;

			OO_SINTa decoredMemSize = OodleLZDecoder_MemorySizeNeeded(OodleLZ_Compressor_Kraken);
			void* decoderMem = malloc(decoredMemSize);
			if (!decoderMem)
			{
				logger.Error(TC("Failed to allocate %llu bytes for Oodle decoder memory while decompressing object file %s"), u64(decoredMemSize), hint);
				return nullptr;
			}
			auto mg = MakeGuard([decoderMem]() { free(decoderMem); });

			u64 left = decompressedSize;
			u32 blockIndex = 0;
			while (left)
			{
				if (u64(readEnd - readPos) < 8)
				{
					logger.Error(TC("Compressed object file block %u header is truncated (Compressed size %llu, Decompressed size %llu) (%s)"), blockIndex, dataSize, decompressedSize, hint);
					return nullptr;
				}
				u32 compressedBlockSize = *(u32*)readPos;
				readPos += 4;
				u32 decompressedBlockSize = *(u32*)readPos;
				readPos += 4;
				if (decompressedBlockSize > left || u64(readEnd - readPos) < compressedBlockSize)
				{
					logger.Error(TC("Compressed object file block %u is invalid (Block compressed %u, Block decompressed %u, Remaining decompressed %llu, Remaining compressed %llu, Compressed size %llu, Decompressed size %llu) (%s)"),
						blockIndex, compressedBlockSize, decompressedBlockSize, left, u64(readEnd - readPos), dataSize, decompressedSize, hint);
					return nullptr;
				}

				OO_SINTa decompLen = OodleLZ_Decompress(readPos, (OO_SINTa)compressedBlockSize, writePos, (OO_SINTa)decompressedBlockSize,
					OodleLZ_FuzzSafe_Yes, OodleLZ_CheckCRC_No, OodleLZ_Verbosity_None, NULL, 0, NULL, NULL, decoderMem, decoredMemSize);
				if (decompLen != decompressedBlockSize)
				{
					logger.Error(TC("Failed to decompress file %s (Compressed size %llu)"), hint, dataSize);
					return nullptr;
				}

				readPos += compressedBlockSize;
				writePos += decompressedBlockSize;
				left -= decompressedBlockSize;
				++blockIndex;
			}

			data = decompressedData;
			dataSize = decompressedSize;
			ownsData = true;
			decompressedDataGuard.Cancel();
		}

		if (IsRadObj(data, dataSize))
		{
			wasRadObj = true;
			AppendRadObjDiagnostics(radObjDiagnostics, data, dataSize);
			u8* decodedData = nullptr;
			u64 decodedSize = 0;
			if (!DecodeRadObj(logger, data, dataSize, decodedData, decodedSize, hint))
			{
				if (ownsData)
					free(data);
				return nullptr;
			}
			if (ownsData)
				free(data);
			data = decodedData;
			dataSize = decodedSize;
			ownsData = true;
		}

		if (IsElfFile(data, dataSize))
			objectFile = new ObjectFileElf();
		else if (IsMachOFile(data, dataSize))
			objectFile = new ObjectFileMachO();
		else if (IsLLVMIRFile(data, dataSize))
			objectFile = new ObjectFileLLVMIR();
		else if (IsCoffFile(data, dataSize))
			objectFile = new ObjectFileCoff();
		else if (IsImportLib(data, dataSize))
			objectFile = new ObjectFileImportLib();
		else
		{
			StringBuffer<2048> details;
			details.Appendf(TC("originalSize=%llu"), originalDataSize);
			if (wasUbaCompressed)
				details.Appendf(TC(", ubaCompressed=true, ubaDecompressedSize=%llu"), ubaDecompressedSize);
			if (wasRadObj)
				details.Appendf(TC(", radObjDecoded=true, %s"), radObjDiagnostics.data);
			details.Append(TC("; finalData: "));
			AppendObjectDataDiagnostics(details, data, dataSize);
			if (ownsData)
				free(data);
			logger.Error(TC("Unknown object file format (Size %llu). Maybe msvc FE IL? (%s). Details: %s"), dataSize, hint, details.data);
			return nullptr;
		}

		objectFile->m_data = data;
		objectFile->m_dataSize = dataSize;
		objectFile->m_ownsData = ownsData;

		if (objectFile->Parse(logger, parseMode, hint))
			return objectFile;

		delete objectFile;
		return nullptr;
	}

	bool ObjectFile::CopyMemoryAndClose()
	{
		u8* data = (u8*)malloc(m_dataSize);
		UBA_ASSERT(false);
		if (!data)
			return false;
		memcpy(data, m_data, m_dataSize);
		if (m_ownsData)
			free(m_data);
		m_data = data;
		m_ownsData = true;
		delete m_file;
		m_file = nullptr;
		return true;
	}

	bool ObjectFile::WriteImportsAndExports(Logger& logger, MemoryBlock& memoryBlock, bool verbose, u8 version)
	{
		auto write = [&](const void* data, u64 dataSize) { memcpy(memoryBlock.Allocate(dataSize, 1, TC("ObjectFile::WriteImportsAndExports")), data, dataSize); };
		if (!WriteImportsAndExports(logger, write, verbose, version))
			return false;
		return true;
	}

	bool ObjectFile::WriteImportsAndExports(Logger& logger, const tchar* exportsFilename, bool verbose, u8 version)
	{
		FileAccessor exportsFile(logger, exportsFilename);
		if (!exportsFile.CreateWrite())
			return false;

		char buffer[256*1024];
		u64 bufferPos = 0;
		auto flush = [&]() { exportsFile.Write(buffer, bufferPos); bufferPos = 0; };
		auto write = [&](const void* data, u64 dataSize) { if (bufferPos + dataSize > sizeof(buffer)) flush(); memcpy(buffer + bufferPos, data, dataSize); bufferPos += dataSize; };

		if (!WriteImportsAndExports(logger, write, verbose, version))
			return false;

		flush();

		return exportsFile.Close();
	}

	template<typename WriteFunc>
	bool ObjectFile::WriteImportsAndExports(Logger& logger, const WriteFunc& write, bool verbose, u8 version)
	{
		write(&version, 1);
		write(&m_type, 1);
		write(&verbose, 1);

		{
			// Sort imports based on name
			Vector<const std::string*> sortedImports;
			sortedImports.resize(m_imports.size());
			u32 i = 0;
			for (auto& symbol : m_imports)
				sortedImports[i++] = &symbol;
			std::sort(sortedImports.begin(), sortedImports.end(), [](const std::string* a, const std::string* b) { return *a < *b; });

			// Write all imports
			for (auto symbol : sortedImports)
			{
				write(symbol->c_str(), symbol->size());
				write("\n", 1);
			}
			write("\n", 1);
		}


		if (verbose)
		{
			// No size/alignment here even at v4: the reader keys this list on the last comma in the line, so extra
			// comma-separated fields would land inside the key. Verbose is a UBA_DEBUG-only dump that already drops
			// the symbol name, and merged-modules links resolve names from the import side regardless.
			for (auto& kv : m_exports)
			{
				write(kv.second.symbol.c_str(), kv.second.symbol.size());
				if (kv.second.isData)
					write(",DATA", 5);
				write("\n", 1);
			}
			write("\n", 1);
		}
		else
		{
			// Sort exports based on stringkey
			struct SortedExport { const StringKey* key; u8 isData; u64 size; u32 alignment; };
			Vector<SortedExport> sortedExports;
			sortedExports.resize(m_exports.size());
			u32 i = 0;
			for (auto& kv : m_exports)
				sortedExports[i++] = { &kv.first, kv.second.isData, kv.second.size, kv.second.alignment };
			std::sort(sortedExports.begin(), sortedExports.end(), [](const SortedExport& a, const SortedExport& b) { return *a.key < *b.key; });

			// Write all exports
			u32 count = u32(sortedExports.size());
			write(&count, sizeof(count));
			for (auto& e : sortedExports)
			{
				write(e.key, sizeof(StringKey));
				write(&e.isData, 1);

				// Data only - functions resolve through the PLT and are never copy-relocated, so paying 12 bytes on
				// the (far more numerous) function exports would bloat every .exi for nothing.
				if (version >= 4 && e.isData)
				{
					write(&e.size, sizeof(e.size));
					write(&e.alignment, sizeof(e.alignment));
				}
			}
		}

		// Explicit exports — verbatim names (length-prefixed) + isData. Sorted by name so the .exi is deterministic.
		// Unlike the export set above (which can be a hash), these names go into the import lib literally, so the
		// string must survive the round-trip regardless of 'verbose'. Only present in v3+ (omitted for legacy v2).
		if (version >= 3)
		{
			Vector<const UnorderedExports::value_type*> sortedExplicit;
			sortedExplicit.reserve(m_explicitExports.size());
			for (auto& kv : m_explicitExports)
				sortedExplicit.push_back(&kv);
			std::sort(sortedExplicit.begin(), sortedExplicit.end(), [](const UnorderedExports::value_type* a, const UnorderedExports::value_type* b) { return a->second.symbol < b->second.symbol; });

			u32 explicitCount = u32(sortedExplicit.size());
			write(&explicitCount, sizeof(explicitCount));
			for (auto* kv : sortedExplicit)
			{
				const std::string& name = kv->second.symbol;
				u32 len = u32(name.size());
				write(&len, sizeof(len));
				write(name.data(), len);
				write(&kv->second.isData, 1);
				if (version >= 4 && kv->second.isData)
				{
					write(&kv->second.size, sizeof(kv->second.size));
					write(&kv->second.alignment, sizeof(kv->second.alignment));
				}
			}
		}
		return true;
	}

	const char* ObjectFile::GetLibName()
	{
		UBA_ASSERT(false);
		return "";
	}

	ObjectFile::~ObjectFile()
	{
		if (m_ownsData)
			free(m_data);
		delete m_file;
	}

	void ObjectFile::RemoveExportedSymbol(const char* symbol)
	{
		m_exports.erase(ToStringKeyRaw(symbol, strlen(symbol)));
	}

	const tchar* ObjectFile::GetFileName() const
	{
		return m_file->GetFileName();
	}

	const UnorderedSymbols& ObjectFile::GetImports() const
	{
		return m_imports;
	}

	const UnorderedExports& ObjectFile::GetExports() const
	{
		return m_exports;
	}

	const UnorderedExports& ObjectFile::GetExplicitExports() const
	{
		return m_explicitExports;
	}

	const UnorderedSymbols& ObjectFile::GetPotentialDuplicates() const
	{
		return m_potentialDuplicates;
	}

	bool ObjectFile::CreateExtraFile(Logger& logger, const StringView& extraObjFilename, const StringView& moduleName, const StringView& platform, const AllExternalImports& allExternalImports, const UnorderedSymbols& allInternalImports, const AllExports& allExports, const AllExports& allExplicitExports, const ExtraExports& extraExports, bool includeExportsInFile)
	{
		ObjectFileCoff objectFileCoff;
		ObjectFileElf objectFileElf;
		
		MemoryBlock memoryBlock(TC("CreateExtraFile"), 64*1024*1024);

		bool res;
		if (extraObjFilename.EndsWith(TCV(".obj")))
			res = ObjectFileCoff::CreateExtraFile(logger, platform, memoryBlock, allExternalImports, allInternalImports, allExports, allExplicitExports, includeExportsInFile);
		else if (extraObjFilename.EndsWith(TCV(".dynlist")))
			res = CreateVersionScript(logger, memoryBlock, allExternalImports, allInternalImports, allExports, extraExports, includeExportsInFile, true);
		else if (extraObjFilename.EndsWith(TCV(".ldscript")))
			res = CreateVersionScript(logger, memoryBlock, allExternalImports, allInternalImports, allExports, extraExports, includeExportsInFile, false);
		else if (extraObjFilename.EndsWith(TCV(".emd")))
			res = CreateEmdFile(logger, memoryBlock, moduleName, allExternalImports, allInternalImports, allExports, includeExportsInFile);
		else if (extraObjFilename.EndsWith(TCV(".exp")))
			res = CreateExportedSymbolsList(logger, memoryBlock, allExternalImports, allInternalImports, allExports, extraExports);
		else
			res = ObjectFileElf::CreateExtraFile(logger, platform, memoryBlock, allExternalImports, allInternalImports, allExports, includeExportsInFile);

		if (!res)
			return false;

		FileAccessor extraFile(logger, extraObjFilename.data);
		if (!extraFile.CreateWrite())
			return false;

		if (!extraFile.Write(memoryBlock.memory, memoryBlock.writtenSize))
			return false;

		return extraFile.Close();
	}

	bool SymbolFile::ParseFile(Logger& logger, const tchar* filename)
	{
		UBA_ASSERT(*filename);
		FileAccessor symFile(logger, filename);
		if (!symFile.OpenMemoryRead())
			return false;
		if (symFile.GetSize() == 0)
			return logger.Error(TC("%s - Import/export file corrupt (size 0)"), filename);

		auto readPos = (const char*)symFile.GetData();

		u8 version = *(u8*)readPos++;
		if (version < 2 || version > SymbolFileVersion)
			return logger.Error(TC("%s - Import/export file version mismatch (application supports 2..%u, file version %u)"), filename, SymbolFileVersion, version);

		type = *(const ObjectFileType*)readPos++;
		bool verbose = *(bool*)readPos++;

		while (*readPos != '\n')
		{
			auto start = readPos;
			while (*readPos != '\n')
				++readPos;
			imports.insert(std::string(start, readPos - start));
			++readPos;
		}
		++readPos;

		if (verbose)
		{
			while (*readPos != '\n')
			{
				auto start = readPos;(void)start;
				const char* comma = nullptr;
				while (*readPos != '\n')
				{
					if (*readPos == ',')
						comma = readPos;
					++readPos;
				}

				auto end = readPos;

				ExportInfo info;
				if (comma)
				{
					end = comma;
					info.isData = true;
				}
				//info.symbol.assign(start, end - start);
				exports.emplace(ToStringKeyRaw(start, end - start), std::move(info));
				++readPos;
			}
			++readPos; // consume the empty-line terminator written after the verbose export list
		}
		else
		{
			u32 count = *(u32*)readPos;
			readPos += sizeof(u32);
			while (count--)
			{
				StringKey key = *(StringKey*)readPos;
				readPos += sizeof(StringKey);
				u8 isData = *readPos != 0;
				++readPos;
				ExportInfo info;
				info.isData = isData;
				if (version >= 4 && isData)
				{
					info.size = *(u64*)readPos;
					readPos += sizeof(u64);
					info.alignment = *(u32*)readPos;
					readPos += sizeof(u32);
				}
				exports.emplace(key, info);
			}
		}

		// Explicit exports — verbatim names (length-prefixed) + isData. Mirrors WriteImportsAndExports.
		// Only present in v3+; legacy v2 files leave explicitExports empty (old UbaObjTool behavior).
		if (version >= 3)
		{
			u32 explicitCount = *(u32*)readPos;
			readPos += sizeof(u32);
			while (explicitCount--)
			{
				u32 len = *(u32*)readPos;
				readPos += sizeof(u32);
				const char* name = readPos;
				readPos += len;
				u8 isData = *readPos != 0;
				++readPos;
				ExportInfo info;
				info.symbol.assign(name, len);
				info.isData = isData;
				if (version >= 4 && isData)
				{
					info.size = *(u64*)readPos;
					readPos += sizeof(u64);
					info.alignment = *(u32*)readPos;
					readPos += sizeof(u32);
				}
				explicitExports.emplace(ToStringKeyRaw(name, len), std::move(info));
			}
		}
		return true;
	}

	bool ObjectFile::CreateVersionScript(Logger& logger, MemoryBlock& memoryBlock, const AllExternalImports& allExternalImports, const UnorderedSymbols& allInternalImports, const AllExports& allExports, const ExtraExports& extraExports, bool includeExportsInFile, bool isDynList)
	{
		auto WriteString = [&](const char* str, u64 strLen) { memcpy(memoryBlock.Allocate(strLen, 1, TC("")), str, strLen); };

		bool isFirst = true;
		auto WriteSymbol = [&](const char* str, u64 strLen)
			{
				if (isFirst)
					WriteString("global:\n", 8);
				WriteString(str, strLen);
				WriteString(";\n", 2);
				isFirst = false;
			};

		//WriteString("VERSION ", 8);
		WriteString("{\n", 2);

		for (auto& imp : allExternalImports)
		{
			StringKey impKey = ToStringKeyRaw(imp.c_str(), imp.size());
			auto findIt = allExports.find(impKey);
			if (findIt != allExports.end())
				WriteSymbol(imp.c_str(), imp.size());
		}

		for (auto& symbol : extraExports)
			WriteSymbol(symbol.c_str(), symbol.size());

		if (!isDynList)
			WriteString("local: *;\n", 10);
		else if (isFirst)
			WriteSymbol("ThisIsAnUnrealEngineModule", 26); // Workaround for tool not liking empty lists

		WriteString("};", 2);

		return true;
	}

	bool ObjectFile::CreateExportedSymbolsList(Logger& logger, MemoryBlock& memoryBlock, const AllExternalImports& allExternalImports, const AllInternalImports& allInternalImports, const AllExports& allExports, const ExtraExports& extraExports)
	{
		// Apple ld64 / ld-prime -exported_symbols_list format: one symbol per line.
		// Symbol names retain the leading underscore from the Mach-O C ABI.
		auto WriteString = [&](const char* str, u64 strLen) { memcpy(memoryBlock.Allocate(strLen, 1, TC("")), str, strLen); };
		auto WriteSymbol = [&](const char* str, u64 strLen)
			{
				WriteString(str, strLen);
				WriteString("\n", 1);
			};

		bool symbolAdded = false;

		for (auto& imp : allExternalImports)
		{
			StringKey impKey = ToStringKeyRaw(imp.c_str(), imp.size());
			auto findIt = allExports.find(impKey);
			if (findIt == allExports.end())
				continue;
			WriteSymbol(imp.c_str(), imp.size());
			symbolAdded = true;
		}

		for (auto& symbol : extraExports)
		{
			WriteSymbol(symbol.c_str(), symbol.size());
			symbolAdded = true;
		}

		if (!symbolAdded)
			WriteSymbol("_ThisIsAnUnrealEngineModule", 27); // ld64 warns (not errors) on a missing symbol; keeps an empty list legal

		return true;
	}

	bool ObjectFile::CreateEmdFile(Logger& logger, MemoryBlock& memoryBlock, const StringView& moduleName, const AllExternalImports& allExternalImports, const UnorderedSymbols& allInternalImports, const AllExports& allExports, bool includeExportsInFile)
	{
		auto WriteString = [&](const char* str, u64 strLen) { memcpy(memoryBlock.Allocate(strLen, 1, TC("")), str, strLen); };

		char moduleName2[256];
		u32 moduleNameLen = StringBuffer<>(moduleName.data).Parse(moduleName2, 256) - 1;

		WriteString("Library: ", 9);
		WriteString(moduleName2, moduleNameLen);
		WriteString(" { export: {\n", 13);

		bool symbolAdded = false;

		for (auto& imp : allExternalImports)
		{
			StringKey impKey = ToStringKeyRaw(imp.c_str(), imp.size());
			auto findIt = allExports.find(impKey);
			if (findIt == allExports.end())
				continue;
			WriteString(imp.c_str(), imp.size());
			WriteString("\n", 1);
			symbolAdded = true;
		}

		if (!symbolAdded)
			WriteString("ThisIsAnUnrealEngineModule\n", 27); // Workaround for tool not liking empty lists

		WriteString("}}", 2);

		return true;
	}
}
