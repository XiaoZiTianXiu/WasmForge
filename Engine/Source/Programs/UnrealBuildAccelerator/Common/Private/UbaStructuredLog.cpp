// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaStructuredLog.h"

#include "UbaFile.h"
#include "UbaLogger.h"
#include "UbaProcessHandle.h"
#include "UbaProcessStartInfo.h"
#include "UbaStringBuffer.h"
#include "UbaSynchronization.h"
#include "UbaTimer.h"

#include <string>

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	void AppendUtf8(std::string& out, const tchar* value, u64 length)
	{
		#if PLATFORM_WINDOWS
		for (const tchar* it = value, *end = value + length; it != end; ++it)
		{
			u32 c = u32(*it);
			if (c >= 0xd800 && c <= 0xdbff && it + 1 != end)
			{
				u32 low = u32(it[1]);
				if (low >= 0xdc00 && low <= 0xdfff)
				{
					c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
					++it;
				}
				else
					c = 0xfffd;
			}
			else if (c >= 0xd800 && c <= 0xdfff)
				c = 0xfffd;
			if (c < 0x80)
				out.push_back(char(c));
			else if (c < 0x800)
			{
				out.push_back(char(0xc0 | (c >> 6)));
				out.push_back(char(0x80 | (c & 0x3f)));
			}
			else if (c < 0x10000)
			{
				out.push_back(char(0xe0 | (c >> 12)));
				out.push_back(char(0x80 | ((c >> 6) & 0x3f)));
				out.push_back(char(0x80 | (c & 0x3f)));
			}
			else
			{
				out.push_back(char(0xf0 | (c >> 18)));
				out.push_back(char(0x80 | ((c >> 12) & 0x3f)));
				out.push_back(char(0x80 | ((c >> 6) & 0x3f)));
				out.push_back(char(0x80 | (c & 0x3f)));
			}
		}
		#else
		out.append(value, size_t(length));
		#endif
	}

	void AppendJsonString(std::string& out, const tchar* value)
	{
		out.push_back('"');
		if (value)
		{
			const tchar* segment = value;
			for (const tchar* it = value;; ++it)
			{
				tchar c = *it;
				if (c != '"' && c != '\\' && c != '\b' && c != '\f' && c != '\n' && c != '\r' && c != '\t' && (u32(c) >= 0x20 || c == 0))
				{
					if (c)
						continue;
				}

				if (segment != it)
					AppendUtf8(out, segment, u64(it - segment));
				if (!c)
					break;

				switch (c)
				{
				case '"': out += "\\\""; break;
				case '\\': out += "\\\\"; break;
				case '\b': out += "\\b"; break;
				case '\f': out += "\\f"; break;
				case '\n': out += "\\n"; break;
				case '\r': out += "\\r"; break;
				case '\t': out += "\\t"; break;
				default:
					static const char Hex[] = "0123456789abcdef";
					out += "\\u00";
					out.push_back(Hex[(u32(c) >> 4) & 15]);
					out.push_back(Hex[u32(c) & 15]);
					break;
				}
				segment = it + 1;
			}
		}
		out.push_back('"');
	}

	const char* GetExecutionTypeName(ProcessExecutionType type)
	{
		static const char* Names[] = { "native", "local", "remote", "cache", "skipped" };
		u32 index = u32(type);
		return index < sizeof_array(Names) ? Names[index] : "unknown";
	}

	void AppendIds(std::string& out, const Vector<u32>& ids)
	{
		for (u32 i = 0; i != ids.size(); ++i)
		{
			if (i)
				out.push_back(',');
			out += std::to_string(ids[i]);
		}
	}

	TString MakeFullPath(const tchar* path)
	{
		StringBuffer<32 * 1024> out;
		out.count = GetFullPathNameW(path, out.capacity, out.data, nullptr);
		return out.count ? out.ToString() : TString(path);
	}

	TString MakePath(const tchar* directory, const tchar* name)
	{
		TString out(directory);
		if (!out.empty() && out.back() != PathSeparator && out.back() != NonPathSeparator)
			out += PathSeparator;
		out += name;
		return out;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct StructuredLogWriter::Impl
	{
		Impl(Logger& logger_, const tchar* directory_, u32 totalProcesses_)
		: logger(logger_)
		, directory(MakeFullPath(directory_))
		, logsDirectory(MakePath(directory.c_str(), TC("logs")))
		, eventsPath(MakePath(directory.c_str(), TC("events.ndjson")))
		, totalProcesses(totalProcesses_)
		{
			if (!*directory_)
				return;
			if (!DirectoryCache().CreateDirectory(logger, directory.c_str()) || !DirectoryCache().CreateDirectory(logger, logsDirectory.c_str()))
				return;
			file = CreateFileW(eventsPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, DefaultAttributes());
			isOpen = file != InvalidFileHandle;
			if (!isOpen)
			{
				logger.Error(TC("Failed to open structured log %s (%s)"), eventsPath.c_str(), LastErrorToText().data);
				return;
			}

			std::string line = "{\"event\":\"run_started\",\"format\":\"uba-slog-ndjson\",\"version\":1,\"timestampUs\":";
			line += std::to_string(GetSystemTimeUs());
			line += ",\"total\":";
			line += std::to_string(totalProcesses);
			line += "}\n";
			Write(line);
		}

		bool Write(const std::string& line)
		{
			if (!isOpen || writeFailed)
				return false;
			if (!WriteFile(logger, eventsPath.c_str(), file, line.data(), line.size()))
			{
				writeFailed = true;
				return false;
			}
			return true;
		}

		bool WriteSidecar(u32 processIndex, const tchar* suffix, const std::string& contents, TString& outPath)
		{
			if (contents.empty())
				return true;
			StringBuffer<64> name;
			name.Appendf(TC("%06u.%s.txt"), processIndex, suffix);
			outPath = MakePath(logsDirectory.c_str(), name.data);
			FileHandle output = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, DefaultAttributes());
			if (output == InvalidFileHandle)
				return logger.Error(TC("Failed to open structured log output %s (%s)"), outPath.c_str(), LastErrorToText().data);
			bool success = WriteFile(logger, outPath.c_str(), output, contents.data(), contents.size());
			success &= CloseFile(outPath.c_str(), output);
			return success;
		}

		Logger& logger;
		TString directory;
		TString logsDirectory;
		TString eventsPath;
		FileHandle file = InvalidFileHandle;
		CriticalSection lock;
		Vector<u32> failedProcessIds;
		u32 totalProcesses = 0;
		u32 completed = 0;
		u32 executed = 0;
		u32 successful = 0;
		u32 failed = 0;
		u32 skipped = 0;
		bool isOpen = false;
		bool writeFailed = false;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	StructuredLogWriter::StructuredLogWriter(Logger& logger, const tchar* directory, u32 totalProcesses)
	: m_impl(new Impl(logger, directory, totalProcesses))
	{
	}

	StructuredLogWriter::~StructuredLogWriter()
	{
		Finish();
		delete m_impl;
	}

	bool StructuredLogWriter::IsOpen() const
	{
		return m_impl->isOpen && !m_impl->writeFailed;
	}

	bool StructuredLogWriter::ProcessFinished(u32 processIndex, const ProcessHandle& process)
	{
		SCOPED_CRITICAL_SECTION(m_impl->lock, lock);
		if (!m_impl->isOpen)
			return false;

		const ProcessStartInfo& info = process.GetStartInfo();
		ProcessExecutionType executionType = process.GetExecutionType();
		u32 exitCode = process.GetExitCode();
		bool skipped = executionType == ProcessExecutionType_Skipped;
		bool failed = !skipped && exitCode != 0;
		std::string stdoutContents;
		std::string stderrContents;
		TString stdoutPath;
		TString stderrPath;

		if (!skipped)
		{
			const Vector<ProcessLogLine>& lines = process.GetLogLines();
			bool hasStderr = false;
			for (const ProcessLogLine& line : lines)
				hasStderr |= line.type <= LogEntryType_Warning;
			for (const ProcessLogLine& line : lines)
			{
				std::string& output = line.type <= LogEntryType_Warning || (failed && !hasStderr) ? stderrContents : stdoutContents;
				AppendUtf8(output, line.text.c_str(), line.text.size());
				output.push_back('\n');
			}
			if (!m_impl->WriteSidecar(processIndex, TC("stdout"), stdoutContents, stdoutPath) || !m_impl->WriteSidecar(processIndex, TC("stderr"), stderrContents, stderrPath))
			{
				m_impl->writeFailed = true;
				return false;
			}
		}

		++m_impl->completed;
		if (skipped)
			++m_impl->skipped;
		else
		{
			if (executionType != ProcessExecutionType_FromCache)
				++m_impl->executed;
			if (failed)
			{
				++m_impl->failed;
				m_impl->failedProcessIds.push_back(processIndex);
			}
			else
				++m_impl->successful;
		}

		std::string line = "{\"event\":\"";
		line += skipped ? "skipped" : failed ? "failed" : "succeeded";
		line += "\",\"timestampUs\":";
		line += std::to_string(GetSystemTimeUs());
		line += ",\"processId\":";
		line += std::to_string(processIndex);
		line += ",\"exitCode\":";
		line += std::to_string(exitCode);
		line += ",\"description\":";
		AppendJsonString(line, info.GetDescription());
		line += ",\"application\":";
		AppendJsonString(line, info.application);
		line += ",\"arguments\":";
		AppendJsonString(line, info.arguments);
		line += ",\"workingDirectory\":";
		AppendJsonString(line, info.workingDir);
		line += ",\"durationMs\":";
		line += std::to_string(TimeToMs(process.GetTotalWallTime()));
		line += ",\"executionType\":\"";
		line += GetExecutionTypeName(executionType);
		line += "\",\"executingHost\":";
		if (process.IsRemote())
			AppendJsonString(line, process.GetExecutingHost());
		else
			line += "null";
		line += ",\"skipReason\":";
		if (skipped)
			AppendJsonString(line, TC("scheduler_skipped"));
		else
			line += "null";
		line += ",\"stdout\":";
		if (stdoutPath.empty())
			line += "null";
		else
			AppendJsonString(line, stdoutPath.c_str());
		line += ",\"stderr\":";
		if (stderrPath.empty())
			line += "null";
		else
			AppendJsonString(line, stderrPath.c_str());
		line += "}\n";
		return m_impl->Write(line);
	}

	bool StructuredLogWriter::Finish()
	{
		SCOPED_CRITICAL_SECTION(m_impl->lock, lock);
		if (!m_impl->isOpen)
			return false;
		std::string line = "{\"event\":\"run_finished\",\"timestampUs\":";
		line += std::to_string(GetSystemTimeUs());
		line += ",\"total\":" + std::to_string(m_impl->totalProcesses);
		line += ",\"completed\":" + std::to_string(m_impl->completed);
		line += ",\"executed\":" + std::to_string(m_impl->executed);
		line += ",\"successful\":" + std::to_string(m_impl->successful);
		line += ",\"failed\":" + std::to_string(m_impl->failed);
		line += ",\"skipped\":" + std::to_string(m_impl->skipped);
		line += ",\"failedProcessIds\":[";
		AppendIds(line, m_impl->failedProcessIds);
		line += "]}\n";
		bool success = m_impl->Write(line);
		success &= CloseFile(m_impl->eventsPath.c_str(), m_impl->file);
		m_impl->file = InvalidFileHandle;
		m_impl->isOpen = false;
		return success && !m_impl->writeFailed;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
