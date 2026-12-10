// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaLlvmDtLto.h"
#include "UbaEvent.h"
#include "UbaFileAccessor.h"
#include "UbaFunctional.h"
#include "UbaProcess.h"
#include "UbaProcessUtils.h"
#include "UbaScheduler.h"
#include "UbaSessionServer.h"

namespace uba
{
	// Keep distributor output with the linker's build output as well as in the session log.
	class LlvmDtLtoLogger : public Logger
	{
	public:
		LlvmDtLtoLogger(Logger& logger, ProcessImpl* producer) : m_logger(logger), m_producer(producer) {}
		void BeginScope() override { m_logger.BeginScope(); }
		void EndScope() override { m_logger.EndScope(); }
		void Log(LogEntryType type, const tchar* str, u32 strLen) override
		{
			if (m_producer && m_producer->IsCancelled())
				return;
			if (m_producer)
				m_producer->LogLine(false, TString(str, strLen), type);
			m_logger.Log(type, str, strLen);
		}
		using Logger::Log;
	private:
		Logger& m_logger;
		ProcessImpl* m_producer;
	};

	// Appends arg to a command line such that tokenizing it yields arg again. On Windows the spawned process tokenizes with
	// the CommandLineToArgvW rules; elsewhere ParseArguments builds argv. Returns false when arg can not be represented
	// (non-Windows: ParseArguments drops empty arguments); a best effort is appended in that case.
	bool AppendLlvmDtLtoArgument(TString& out, const tchar* arg, u64 argLen)
	{
		if (!out.empty())
			out += ' ';

		bool needsQuotes = argLen == 0;
		for (u64 i = 0; i != argLen && !needsQuotes; ++i)
		{
			tchar c = arg[i];
			needsQuotes = c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\"'; // \r: ParseArguments strips a trailing CR from an unquoted last argument
#if !PLATFORM_WINDOWS
			needsQuotes |= c == '\'' || c == '\\'; // ParseArguments interprets these when unquoted
#endif
		}
		if (!needsQuotes)
		{
			out.append(arg, argLen);
			return true;
		}

#if PLATFORM_WINDOWS
		// A quote inside the argument is escaped, and backslashes are doubled only where they precede a quote or the closing quote
		auto addBackslashes = [&](u64 count) { while (count--) out += '\\'; };
		out += '\"';
		u64 backslashes = 0;
		for (u64 i = 0; i != argLen; ++i)
		{
			tchar c = arg[i];
			if (c == '\\')
			{
				++backslashes;
				continue;
			}
			addBackslashes(c == '\"' ? backslashes * 2 + 1 : backslashes);
			backslashes = 0;
			out += c;
		}
		addBackslashes(backslashes * 2);
		out += '\"';
		return true;
#else
		// Inside single quotes ParseArguments takes everything literally, so only the apostrophe itself needs handling:
		// close the quotes, emit it escaped (a literal apostrophe outside quotes), and reopen them.
		out += '\'';
		for (u64 i = 0; i != argLen; ++i)
		{
			if (arg[i] == '\'')
				out.append(TC("'\\''"), 4);
			else
				out += arg[i];
		}
		out += '\'';
		return argLen != 0;
#endif
	}

	namespace
	{
		void AppendCodePoint(TString& out, u32 cp)
		{
			if constexpr (sizeof(tchar) == 2)
			{
				if (cp <= 0xFFFF)
				{
					out += tchar(cp);
					return;
				}
				cp -= 0x10000;
				out += tchar(0xD800 + (cp >> 10));
				out += tchar(0xDC00 + (cp & 0x3FF));
				return;
			}
			else if (cp < 0x80)
				out += tchar(cp);
			else if (cp < 0x800)
			{
				out += tchar(0xC0 | (cp >> 6));
				out += tchar(0x80 | (cp & 0x3F));
			}
			else if (cp < 0x10000)
			{
				out += tchar(0xE0 | (cp >> 12));
				out += tchar(0x80 | ((cp >> 6) & 0x3F));
				out += tchar(0x80 | (cp & 0x3F));
			}
			else
			{
				out += tchar(0xF0 | (cp >> 18));
				out += tchar(0x80 | ((cp >> 12) & 0x3F));
				out += tchar(0x80 | ((cp >> 6) & 0x3F));
				out += tchar(0x80 | (cp & 0x3F));
			}
		}

		u32 ReadHex4(const char* p, const char* end)
		{
			if (end - p < 4)
				return ~0u;
			u32 v = 0;
			for (u32 i = 0; i != 4; ++i)
			{
				char c = p[i];
				u32 d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : ~0u;
				if (d == ~0u)
					return ~0u;
				v = (v << 4) | d;
			}
			return v;
		}

		// Decodes the body of a json string (between the quotes) including all escapes; raw utf-8 is converted to tchar.
		// Returns false on a malformed escape, malformed utf-8, or a NUL character, which would truncate the argument at every consumer.
		bool DecodeJsonString(const char* begin, const char* end, TString& out)
		{
			for (const char* it = begin; it != end;)
			{
				u8 c = u8(*it++);
				if (c == 0)
					return false;
				if (c != '\\')
				{
					if (c < 0x80)
					{
						out += tchar(c);
						continue;
					}
					// Strict utf-8: valid leading byte, the right number of continuation bytes, no overlong forms (which is how
					// C0 80 would smuggle a NUL past the checks above), no surrogates, nothing beyond U+10FFFF
					u32 extra, cp, minCp;
					if (c >= 0xC2 && c <= 0xDF) { extra = 1; cp = c & 0x1F; minCp = 0x80; }
					else if (c >= 0xE0 && c <= 0xEF) { extra = 2; cp = c & 0x0F; minCp = 0x800; }
					else if (c >= 0xF0 && c <= 0xF4) { extra = 3; cp = c & 0x07; minCp = 0x10000; }
					else
						return false; // stray continuation byte or invalid leading byte
					for (; extra; --extra)
					{
						if (it == end || (u8(*it) & 0xC0) != 0x80)
							return false; // truncated sequence or invalid continuation byte
						cp = (cp << 6) | (u8(*it++) & 0x3F);
					}
					if (cp < minCp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
						return false; // overlong, out of range or a surrogate
					AppendCodePoint(out, cp);
					continue;
				}
				if (it == end)
					return false; // dangling backslash
				char e = *it++;
				switch (e)
				{
				case 'b': out += tchar('\b'); break;
				case 'f': out += tchar('\f'); break;
				case 'n': out += tchar('\n'); break;
				case 'r': out += tchar('\r'); break;
				case 't': out += tchar('\t'); break;
				case 'u':
				{
					u32 cp = ReadHex4(it, end);
					if (cp == ~0u)
						return false; // \u must be followed by four hex digits
					if (cp == 0)
						return false; // embedded NUL
					it += 4;
					if (cp >= 0xDC00 && cp <= 0xDFFF)
						return false; // isolated low surrogate
					if (cp >= 0xD800 && cp <= 0xDBFF)
					{
						// A high surrogate must be immediately followed by an escaped low surrogate
						if (end - it < 6 || it[0] != '\\' || it[1] != 'u')
							return false;
						u32 low = ReadHex4(it + 2, end);
						if (low < 0xDC00 || low > 0xDFFF)
							return false;
						cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
						it += 6;
					}
					AppendCodePoint(out, cp);
					break;
				}
				case '\"': case '\\': case '/': out += tchar(e); break;
				default: return false; // not a json escape
				}
			}
			return true;
		}

		// A bounded streaming reader: validate the whole document, but only retain DTLTO fields.
		class JobFileReader
		{
		public:
			JobFileReader(const char* data, u64 size) : m_pos(data), m_end(data + size) {}

			bool Consume(char c)
			{
				SkipWhitespace();
				if (m_pos == m_end || *m_pos != c)
					return false;
				++m_pos;
				return true;
			}

			bool AtEnd() { SkipWhitespace(); return m_pos == m_end; }

			bool ReadString(TString& out)
			{
				if (!Consume('"'))
					return false;
				const char* begin = m_pos;
				while (m_pos != m_end)
				{
					char c = *m_pos++;
					if (c == '"')
						return DecodeJsonString(begin, m_pos - 1, out);
					if (u8(c) < 0x20)
						return false;
					if (c == '\\')
					{
						if (m_pos == m_end)
							return false;
						++m_pos;
					}
				}
				return false;
			}

			bool ReadObject(const Function<bool(const TString&)>& member)
			{
				if (m_depth == 64 || !Consume('{'))
					return false;
				++m_depth;
				auto depthGuard = MakeGuard([&]() { --m_depth; });
				if (Consume('}'))
					return true;
				do
				{
					TString key;
					if (!ReadString(key) || !Consume(':') || !member(key))
						return false;
					if (Consume('}'))
						return true;
				} while (Consume(','));
				return false;
			}

			bool ReadArray(const Function<bool()>& element)
			{
				if (m_depth == 64 || !Consume('['))
					return false;
				++m_depth;
				auto depthGuard = MakeGuard([&]() { --m_depth; });
				if (Consume(']'))
					return true;
				do
				{
					if (!element())
						return false;
					if (Consume(']'))
						return true;
				} while (Consume(','));
				return false;
			}

			bool ReadArgs(Vector<TString>& out)
			{
				return ReadArray([&]() { return ReadString(out.emplace_back()); });
			}

			bool SkipValue()
			{
				SkipWhitespace();
				if (m_pos == m_end)
					return false;
				switch (*m_pos)
				{
				case '{': return ReadObject([&](const TString&) { return SkipValue(); });
				case '[': return ReadArray([&]() { return SkipValue(); });
				case '"': { TString ignored; return ReadString(ignored); }
				case 't': return ReadLiteral("true");
				case 'f': return ReadLiteral("false");
				case 'n': return ReadLiteral("null");
				default: return ReadNumber();
				}
			}

		private:
			void SkipWhitespace()
			{
				while (m_pos != m_end && (*m_pos == ' ' || *m_pos == '\t' || *m_pos == '\r' || *m_pos == '\n'))
					++m_pos;
			}

			bool ReadLiteral(const char* value)
			{
				while (*value)
					if (m_pos == m_end || *m_pos++ != *value++)
						return false;
				return true;
			}

			bool ReadDigits()
			{
				const char* begin = m_pos;
				while (m_pos != m_end && *m_pos >= '0' && *m_pos <= '9')
					++m_pos;
				return m_pos != begin;
			}

			bool ReadNumber()
			{
				if (*m_pos == '-')
					++m_pos;
				if (m_pos == m_end)
					return false;
				if (*m_pos == '0')
					++m_pos;
				else if (!ReadDigits())
					return false;
				if (m_pos != m_end && *m_pos == '.')
				{
					++m_pos;
					if (!ReadDigits())
						return false;
				}
				if (m_pos != m_end && (*m_pos == 'e' || *m_pos == 'E'))
				{
					++m_pos;
					if (m_pos != m_end && (*m_pos == '+' || *m_pos == '-'))
						++m_pos;
					if (!ReadDigits())
						return false;
				}
				return true;
			}

			const char* m_pos;
			const char* m_end;
			u32 m_depth = 0;
		};

		bool ReadCommand(JobFileReader& reader, LlvmDtLtoCommand& command)
		{
			TString decoded;
			if (!reader.ReadString(decoded))
				return false;
			bool argumentsOk = true;
			u32 droppedTokens = 0;
			ParseArguments(decoded.c_str(), decoded.size(), [&](const tchar* arg, u32 argLen)
				{
					if (command.application.empty())
						command.application = TString(arg, argLen);
					else if (!AppendLlvmDtLtoArgument(command.arguments, arg, argLen))
						argumentsOk = false;
				}, &droppedTokens);
			return argumentsOk && !droppedTokens && !command.application.empty();
		}
	}

	bool ParseLlvmDtLtoJson(const char* data, u64 dataLen, Vector<LlvmDtLtoCommand>& outCommands, Vector<TString>& outCommonArgs, Vector<Vector<TString>>& outJobsArgs, LlvmDtLtoInputs* outInputs)
	{
		if (!data || !dataLen)
			return false;
		JobFileReader reader(data, dataLen);
		Vector<LlvmDtLtoCommand> commands;
		Vector<TString> commonArgs;
		Vector<Vector<TString>> jobsArgs;
		LlvmDtLtoInputs inputs;
		bool hasCommon = false, hasJobs = false, hasCommands = false, hasCommand = false;
		bool ok = reader.ReadObject([&](const TString& key)
			{
				if (key == TC("common"))
				{
					if (hasCommon)
						return false;
					hasCommon = true;
					bool hasArgs = false, hasInputs = false;
					return reader.ReadObject([&](const TString& commonKey)
						{
							if (commonKey == TC("inputs"))
							{
								if (hasInputs)
									return false;
								hasInputs = true;
								return reader.ReadArgs(inputs.common);
							}
							if (commonKey != TC("args"))
								return reader.SkipValue();
							if (hasArgs)
								return false;
							hasArgs = true;
							return reader.ReadArgs(commonArgs);
						});
				}
				if (key == TC("jobs") || key == TC("commands"))
				{
					bool commandFormat = key == TC("commands");
					bool& hasArray = commandFormat ? hasCommands : hasJobs;
					if (hasArray)
						return false;
					hasArray = true;
					return reader.ReadArray([&]()
						{
							bool hasArgs = false, hasJobCommand = false, hasInputs = false;
							auto& jobInputs = inputs.jobs.emplace_back();
							bool result = reader.ReadObject([&](const TString& jobKey)
								{
									if (jobKey == TC("inputs"))
									{
										if (hasInputs)
											return false;
										hasInputs = true;
										return reader.ReadArgs(jobInputs);
									}
									if (jobKey == TC("command"))
									{
										if (hasJobCommand || hasArgs)
											return false;
										hasJobCommand = true;
										return ReadCommand(reader, commands.emplace_back());
									}
									if (!commandFormat && jobKey == TC("args"))
									{
										if (hasArgs || hasJobCommand)
											return false;
										hasArgs = true;
										return reader.ReadArgs(jobsArgs.emplace_back());
									}
									return reader.SkipValue();
								});
							return result && (hasArgs || hasJobCommand);
						});
				}
				if (key == TC("command"))
				{
					if (hasCommand)
						return false;
					hasCommand = true;
					return ReadCommand(reader, commands.emplace_back());
				}
				return reader.SkipValue();
			});
		if (!ok || !reader.AtEnd() || (!commands.empty() && (!commonArgs.empty() || !jobsArgs.empty())))
			return false;
		outCommands = std::move(commands);
		outCommonArgs = std::move(commonArgs);
		outJobsArgs = std::move(jobsArgs);
		if (outInputs)
			*outInputs = std::move(inputs);
		return true;
	}

	namespace
	{
		void DevirtualizeJobPath(SessionServer& session, StringBufferBase& path, RootsHandle rootsHandle)
		{
			// A linker may use layered roots. Already-local paths need no translation.
			for (u32 i = 0; path.count >= 2 && i != 4; ++i)
			{
				TString before(path.data, path.count);
				if (!session.DevirtualizePath(path, rootsHandle, false) || before == TString(path.data, path.count))
					break;
			}
		}
	}

	bool RunLlvmDtLtoJobs(Scheduler& scheduler, const tchar* jsonFilename, const tchar* workingDir, const tchar* description, RootsHandle rootsHandle, ProcessImpl* producer)
	{
		SessionServer& session = scheduler.GetSession();
		LlvmDtLtoLogger logger(session.GetLogger(), producer);

		// Under vfs the linker passes a virtualized json path; this read runs outside detours so it needs the real path
		StringBuffer<> jsonFile(jsonFilename);
		DevirtualizeJobPath(session, jsonFile, rootsHandle);
		StringBuffer<> jobWorkingDir(workingDir);
		DevirtualizeJobPath(session, jobWorkingDir, rootsHandle);

		FileAccessor fa(logger, jsonFile.data);
		if (!fa.OpenMemoryRead())
			return false;

		auto data = (const char*)fa.GetData();
		u64 dataLen = fa.GetSize();
		Vector<LlvmDtLtoCommand> commands;
		Vector<TString> dtltoCommonArgs;
		Vector<Vector<TString>> dtltoJobsArgs;
		LlvmDtLtoInputs inputs;
		if (!ParseLlvmDtLtoJson(data, dataLen, commands, dtltoCommonArgs, dtltoJobsArgs, &inputs))
			return logger.Error(TC("Failed to parse distributor job file %s (malformed json or an argument that can not be represented on the command line)"), jsonFilename);

		if (commands.empty() && !dtltoCommonArgs.empty())
		{
			// Preserve the linker's argument spelling: ThinLTO uses input paths as module identifiers in the index.
			// Scheduled backends inherit rootsHandle and resolve virtual paths through detours.
			bool argumentsOk = true;
			for (auto& jobArgs : dtltoJobsArgs)
			{
				LlvmDtLtoCommand& command = commands.emplace_back();
				command.application = dtltoCommonArgs[0];
				auto appendArg = [&](const TString& arg)
					{
						if (!AppendLlvmDtLtoArgument(command.arguments, arg.c_str(), arg.size()))
							argumentsOk = logger.Error(TC("Argument can not be represented on the command line for %s: '%s'"), jsonFilename, arg.c_str());
					};
				for (u64 j = 1, jc = dtltoCommonArgs.size(); j != jc; ++j)
					appendArg(dtltoCommonArgs[j]);
				for (auto& arg : jobArgs)
					appendArg(arg);
			}
			if (!argumentsOk)
				return false;
		}

		if (commands.empty())
			return logger.Error(TC("Found no commands to run in %s"), jsonFilename);
		for (const auto& command : commands)
			if (command.application.empty())
				return logger.Error(TC("Missing compiler in LLVM DTLTO job file %s"), jsonFilename);

		// Temp inputs belong to the linker, not the main directory table. Register their existing
		// backing files once, then expose only the inputs declared for each independent backend.
		Vector<TString> overlays;
		overlays.resize(commands.size());
		UnorderedSet<StringKey> registeredInputs;
		Vector<TString> registeredFiles;
		auto releaseInputs = MakeGuard([&]()
			{
				for (auto& file : registeredFiles)
					session.DeleteVirtualFile(file.c_str(), false);
			});
		StringBuffer<> tempRoot(session.GetTempPath());
		if constexpr (CaseInsensitiveFs)
			tempRoot.MakeLower();
		jobWorkingDir.EnsureEndsWithSlash();
		for (u64 i = 0; i != commands.size(); ++i)
		{
			auto addInputs = [&](const Vector<TString>& files)
				{
					for (const auto& file : files)
					{
						if (file.empty())
							return logger.Error(TC("Empty input path in LLVM DTLTO job file %s"), jsonFilename);
						StringBuffer<> path(file);
						DevirtualizeJobPath(session, path, rootsHandle);
						StringBuffer<> fixed;
						FixPath(fixed, path, jobWorkingDir);
						StringBuffer<> keyPath(fixed);
						if constexpr (CaseInsensitiveFs)
							keyPath.MakeLower();
						if (!keyPath.StartsWith(tempRoot))
							continue;
						if (fixed.Contains(';'))
							return logger.Error(TC("LLVM DTLTO overlay input contains a separator: %s"), fixed.data);
						if (registeredInputs.insert(ToStringKey(keyPath)).second)
						{
							u64 size;
							u32 attributes;
							if (!FileExists(logger, fixed.data, &size, &attributes) || IsDirectory(attributes))
								return logger.Error(TC("Failed to read LLVM DTLTO input metadata: %s"), fixed.data);
							if (!session.RegisterVirtualFile(fixed.data, fixed.data, 0, size, false))
								return false;
							registeredFiles.emplace_back(fixed.data);
						}
						if (!overlays[i].empty())
							overlays[i] += ';';
						overlays[i] += fixed.data;
					}
					return true;
				};
			if (!addInputs(inputs.common) || (i < inputs.jobs.size() && !addInputs(inputs.jobs[i])))
				return false;
		}
		// Publish ordinary outputs (including backend indexes outside temp) after temp inputs
		// have their own mappings. The temp retention rules must not promote these into main.
		if (producer && !producer->WriteFilesToDisk())
			return logger.Error(TC("Failed to flush linker outputs before LLVM DTLTO jobs from %s"), jsonFile.data);

		Event done(EventResetType_Manual);
		struct Context
		{
			Logger& logger;
			Event& done;
			Atomic<u32> counter;
			Atomic<bool> success = true;
		} context { logger, done, u32(commands.size()) }; // Seeded up front: an early exit must not drain the counter while later commands are still being enqueued

		auto exitedFunc = [](void* userData, const ProcessHandle& ph, ProcessExitedResponse&)
			{
				auto& context = *(Context*)userData;
				if (ph.GetExitCode() == ProcessCancelExitCode || ph.GetExecutionType() == ProcessExecutionType_Skipped)
					context.success = false; // Cancellation is unsuccessful, but must not replay process output.
				else if (ph.GetExitCode() != 0)
				{
					context.success = false;
					for (auto& line : ph.GetLogLines())
						context.logger.Log(LogEntryType_Error, line.text);
					if (ph.GetLogLines().empty())
						context.logger.Error(TC("LLVM DTLTO backend failed (exit code %u): %s %s"), ph.GetExitCode(),
							ph.GetStartInfo().application, ph.GetStartInfo().arguments);
				}
				else // Backends can print diagnostics and still exit 0 (e.g. failing to load the index emits an empty object). Surface diagnostics as warnings and everything else as plain output.
					for (auto& line : ph.GetLogLines())
					{
						bool isDiagnostic = Contains(line.text.c_str(), TC("error")) || Contains(line.text.c_str(), TC("warning"));
						context.logger.Log(isDiagnostic ? LogEntryType_Warning : LogEntryType_Info, line.text);
					}

				if (!--context.counter)
					context.done.Set();
			};

		for (u64 i = 0; i != commands.size(); ++i)
		{
			auto& command = commands[i];
			StringBuffer<> application(command.application);
			DevirtualizeJobPath(session, application, rootsHandle);
			ProcessStartInfo si;
			si.application = application.data;
			si.workingDir = jobWorkingDir.data;
			si.arguments = command.arguments.c_str();
			si.description = description;
			si.exitedFunc = exitedFunc;
			si.userData = &context;
			si.rootsHandle = rootsHandle;
			si.overlayFiles = overlays[i].c_str();
			StringBuffer<> logFile;
			if (producer && *producer->GetStartInfo().logFile)
			{
				// These are independent scheduled processes, so inherit logging explicitly.
				// A linker can submit more than one batch; keep every backend log distinct.
				static Atomic<u32> nextLogId = 0;
				logFile.Append(producer->GetStartInfo().logFile);
				if (logFile.EndsWith(TCV(".log")))
					logFile.Resize(logFile.count - 4);
				logFile.Append(TCV("_DTLTO")).AppendValue(++nextLogId).Append(TCV(".log"));
				si.logFile = logFile.data;
			}
			// The scheduler copies the start info before this iteration ends.
			scheduler.EnqueueProcess({si});
		}

		session.ReenableRemoteExecution();

		// Callbacks own references to context until every backend has finished.
		if (!done.IsSet())
			return false;
		return context.success;
	}

	bool RunLlvmDtLto(SessionServer& session, ProcessImpl& process, const tchar* arguments, const tchar* workingDir)
	{
		LlvmDtLtoLogger logger(session.GetLogger(), &process);
		StringBuffer<> workingDirWithSlash(workingDir);
		if (!workingDirWithSlash.IsEmpty())
			workingDirWithSlash.EnsureEndsWithSlash();
		StringBuffer<> jsonFile;
		ParseArguments(arguments, [&](const tchar* arg, u32 argLen)
			{
				StringView value(arg, argLen);
				if (value.EndsWith(TCV(".json")))
				{
					jsonFile.Clear();
					FixPath(jsonFile, value, ToView(workingDirWithSlash));
				}
			});
		if (jsonFile.IsEmpty())
			return logger.Error(TC("No LLVM DTLTO job file in %s"), arguments);
		Scheduler* scheduler = session.GetOuterScheduler();
		if (!scheduler)
			return logger.Error(TC("LLVM DTLTO requires a scheduler"));
		ProcessImpl* rootProcess = &process;
		while (rootProcess->m_parentProcess)
			rootProcess = rootProcess->m_parentProcess;
		return scheduler->RunWithReleasedProcessWeight(*rootProcess, [&]()
			{
				return RunLlvmDtLtoJobs(*scheduler, jsonFile.data, workingDir, TC("LLVM DTLTO"), rootProcess->GetStartInfo().rootsHandle, rootProcess);
			});
	}
}
