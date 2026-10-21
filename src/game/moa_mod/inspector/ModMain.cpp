/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// The entry points of the inspector mod DLL. The mod loader (version.dll) loads the DLL from the folder `mods` of the
// game and calls these functions. The inspector reads the object `inspector` of mods.json and answers the queries of
// the tools on 127.0.0.1: its own queries (the dump of the managed types, the types, the call of a method) and the
// queries of the loader and of the other mods, which it calls through the loader.

#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <moa_mod/api/ModApi.h>
#include <moa_mod/inspector/InspectorSettings.h>
#include <moa_mod/inspector/Protocol.h>
#include <moa_mod/inspector/QueryTable.h>
#include <moa_mod/inspector/Server.h>
#include <moa_mod/sdk/HostLogSink.h>
#include <moa_mod/sdk/ModHost.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <windows.h>

#include "moa_mod/Il2Cpp.h"
#include "moa_mod/Managed.h"
#include "moa_mod/ModStatus.h"
#include "moa_mod/inspector/Dumper.h"
#include "moa_mod/inspector/GameQueries.h"

namespace moa_mod::inspector
{

namespace
{
constexpr const char* k_ModVersion = "0.1.0";
/// The longest time that a query waits for the main thread. The research mod waits the same time.
constexpr auto k_MainThreadTimeout = std::chrono::seconds(5);
/// The two copies of the game on the computer of the developer. The mod writes nothing into them.
constexpr const wchar_t* k_OriginalGameFolder = L"D:/masters_of_Albion_original";
constexpr const wchar_t* k_SteamGameFolder = L"F:/SteamLibrary/steamapps/common/Masters of Albion";

[[nodiscard]] std::optional<std::string> ReadEnvironment(const char* name)
{
	std::array<char, 1024> value {};
	const auto length = GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
	if (length == 0 || length >= value.size())
	{
		return std::nullopt;
	}
	return std::string(value.data(), length);
}

struct InspectorState;

/// The queries of the loader and of the other mods. The loader calls them on the main thread, so each call goes there
/// as a task and the query thread waits for the answer.
class LoaderQueries final: public RemoteQueries
{
public:
	explicit LoaderQueries(InspectorState& state)
	    : _state(state)
	{
	}

	moa::Result<std::vector<RemoteQuery>> List() override;
	moa::Result<nlohmann::json> Call(const std::string& name, const nlohmann::json& params) override;

private:
	InspectorState& _state;
};

/// The state of the inspector. It lives from `MoaModInit` until the process ends, because the query threads use it.
struct InspectorState
{
	std::unique_ptr<sdk::ModHost> host;
	std::shared_ptr<sdk::HostLogSink> sink;
	Il2CppApi api;
	std::optional<Managed> managed;
	std::unique_ptr<Dumper> dumper;
	std::unique_ptr<ClassList> classes;
	ModStatus status {"inspector"};
	/// The settings that the user asked for, and the settings of the start. All fields work only after a restart.
	InspectorSettings requested;
	InspectorSettings live;
	bool started = false;
	/// The folder of the dump of this build. Empty if the folder is not correct.
	std::filesystem::path dumpFolder;
	/// The file that tells the tools the port. Empty if the inspector does not listen.
	std::filesystem::path portFile;
	std::unique_ptr<LoaderQueries> remote;
	std::unique_ptr<QueryTable> table;
	std::unique_ptr<Server> server;
	/// The game quits: the table of the loader is not valid after `MoaModShutdown`.
	std::atomic<bool> stopping = false;
};

/// The state. `MoaModInit` makes it, and nothing deletes it: the query threads can run until the process ends.
InspectorState* s_state = nullptr;

/// Post work to the main thread through the loader.
[[nodiscard]] MainThreadPoster PosterOf(InspectorState& state)
{
	return [&state](std::function<void()> task) { return !state.stopping.load() && state.host->PostTask(std::move(task)); };
}

moa::Result<std::vector<RemoteQuery>> LoaderQueries::List()
{
	if (_state.stopping.load())
	{
		return moa::MakeError("the game quits");
	}
	auto list = _state.host->ListQueries();
	if (!list)
	{
		return list.GetError();
	}
	return ParseRemoteQueries(*list);
}

moa::Result<nlohmann::json> LoaderQueries::Call(const std::string& name, const nlohmann::json& params)
{
	auto* state = &_state;
	return RunAndWait(
	    PosterOf(_state),
	    [state, name, params] {
		    auto answer = state->host->CallQuery(name, params);
		    if (!answer)
		    {
			    throw std::runtime_error(answer.GetError().message);
		    }
		    return *answer;
	    },
	    k_MainThreadTimeout);
}

/// The folders that the inspector must not write to: the game folders.
[[nodiscard]] std::vector<std::filesystem::path> GameFolders(const InspectorState& state)
{
	return {PathOf(state.host->GameFolder()), std::filesystem::path(k_OriginalGameFolder),
	        std::filesystem::path(k_SteamGameFolder)};
}

/// Write the dump of the managed types to the dump folder of this build. Any thread: it attaches the thread itself.
[[nodiscard]] nlohmann::json RunDump(InspectorState& state)
{
	if (state.dumpFolder.empty())
	{
		throw std::runtime_error("the dump folder is not correct; see the log and inspector.dumpFolder");
	}
	const ThreadAttachment attachment(state.api);
	auto summary = state.dumper->Write(state.dumpFolder);
	if (!summary)
	{
		throw std::runtime_error(summary.GetError().message);
	}
	spdlog::info("inspector: dump: {} assemblies, {} classes, {} fields, {} methods, {} classes skipped in {}",
	             summary->assemblies, summary->classes, summary->fields, summary->methods, summary->skipped,
	             summary->folder.string());
	return {
	    {"folder", summary->folder.string()}, {"assemblies", summary->assemblies}, {"classes", summary->classes},
	    {"fields", summary->fields},          {"methods", summary->methods},       {"skipped", summary->skipped},
	};
}

/// Add the queries of the inspector itself. They are the generic queries of the research mod.
void AddQueries(InspectorState& state)
{
	auto& table = *state.table;
	table.Add("ping", "The process, the port, the build, the dump folder and the names of all queries.",
	          [&state](const nlohmann::json& /*params*/) {
		          return nlohmann::json {
		              {"pid", GetCurrentProcessId()},
		              {"port", state.server ? state.server->Port() : 0},
		              {"buildGuid", state.host->BuildGuid()},
		              {"dumpFolder", state.dumpFolder.string()},
		              {"server", "inspector.dll"},
		              {"version", k_ModVersion},
		              {"queries", state.table->Names()},
		          };
	          });
	table.Add("queries.list", "The name, the help text and the mod of each query.",
	          [&state](const nlohmann::json& /*params*/) { return state.table->Describe(); });
	table.Add("dump.run", "Write the dump of the managed types (types.jsonl, methods.tsv, summary.json).",
	          [&state](const nlohmann::json& /*params*/) { return RunDump(state); });
	table.Add("types.find", "Find the managed types whose full name matches a regular expression: pattern, limit.",
	          [&state](const nlohmann::json& params) { return FindTypes(*state.classes, params); });
	table.Add("type.describe", "Describe one managed type by its full name: name.",
	          [&state](const nlohmann::json& params) { return DescribeType(*state.classes, *state.dumper, params); });
	table.Add("objects.call",
	          "Call a static method or a method of a singleton of the game: namespace, class, method, static, args (or "
	          "int). For research and tests only.",
	          [&state](const nlohmann::json& params) {
		          if (!state.managed)
		          {
			          throw std::runtime_error("the inspector did not find the il2cpp exports that a call needs");
		          }
		          auto answer = RunAndWait(
		              PosterOf(state), [&state, params] { return CallMethod(*state.managed, params); }, k_MainThreadTimeout);
		          if (!answer)
		          {
			          throw std::runtime_error(answer.GetError().message);
		          }
		          return *answer;
	          });
}

/// Answer one line of a connection. A query thread calls it.
[[nodiscard]] std::string Handle(InspectorState& state, const std::string& line)
{
	auto request = ParseRequest(line);
	if (!request)
	{
		return FormatAnswer(Failure(nullptr, request.GetError().message));
	}
	if (state.stopping.load())
	{
		return FormatAnswer(Failure(request->id, "the game quits"));
	}
	// Stay attached only while the thread answers. IL2CPP waits at shutdown for each attached thread, so a client that
	// keeps its connection open must not keep the thread attached.
	const ThreadAttachment attachment(state.api);
	return FormatAnswer(state.table->Answer(*request));
}

/// Write the file that tells the tools the port of this game.
void WritePortFile(InspectorState& state, uint16_t port)
{
	std::error_code error;
	const auto folder = std::filesystem::temp_directory_path(error) / "moa-inspector";
	if (error)
	{
		spdlog::warn("inspector: no temporary folder ({}); the tools need the port", error.message());
		return;
	}
	std::filesystem::create_directories(folder, error);
	const auto pid = static_cast<uint32_t>(GetCurrentProcessId());
	const auto path = folder / PortFileName(pid);
	std::ofstream file(path, std::ios::binary);
	file << PortFileJson(pid, port, state.host->BuildGuid(), state.host->GameFolder()).dump(2) << '\n';
	if (!file)
	{
		spdlog::warn("inspector: the port file {} cannot be written", path.string());
		return;
	}
	state.portFile = path;
}

/// Write the dump on a thread of its own, if the settings ask for it and the folder of this build has no dump.
void DumpAtStart(InspectorState& state)
{
	if (!state.live.dumpAtStart || state.dumpFolder.empty())
	{
		return;
	}
	std::error_code error;
	if (std::filesystem::exists(state.dumpFolder / "summary.json", error))
	{
		spdlog::info("inspector: the dump of this build is in {}", state.dumpFolder.string());
		return;
	}
	std::thread([&state] {
		try
		{
			(void)RunDump(state);
		}
		catch (const std::exception& failure)
		{
			spdlog::error("inspector: dump: {}", failure.what());
		}
	}).detach();
}

/// Start with the first settings. The loader gives them after the inits of all mods, before the first frame.
void Start(InspectorState& state)
{
	state.started = true;
	state.status.SetEnabled(state.live.enabled);
	state.dumpFolder = DumpFolder(state.live, ReadEnvironment("MOA_NOTES_ROOT"), PathOf(state.host->SettingsFolder()),
	                              state.host->BuildGuid());
	if (auto checked = CheckOutsideGameFolders(state.dumpFolder, GameFolders(state)); !checked)
	{
		spdlog::error("inspector: dump folder: {}; dump.run is off", checked.GetError().message);
		state.dumpFolder.clear();
	}
	if (!state.live.enabled)
	{
		spdlog::info("inspector: off in the settings; a change of inspector.enabled works after a restart of the game");
		return;
	}
	auto port = ResolvePort(ReadEnvironment("MOA_INSPECT_PORT"), state.live.port);
	if (!port)
	{
		state.status.SetError(port.GetError().message);
		return;
	}
	state.server = std::make_unique<Server>([&state](const std::string& line) { return Handle(state, line); });
	if (auto started = state.server->Start(*port); !started)
	{
		state.status.SetError(started.GetError().message);
		return;
	}
	state.status.SetReady(true);
	spdlog::info("inspector: listens on 127.0.0.1:{} (build {}, dump folder {})", *port, state.host->BuildGuid(),
	             state.dumpFolder.string());
	WritePortFile(state, *port);
	DumpAtStart(state);
}

/// Read the object `inspector` of mods.json. The first settings start the inspector, also when the object is not
/// correct: then the defaults apply.
moa::Result<void> Load(InspectorState& state, const nlohmann::json& object)
{
	auto next = ReadInspectorSettings(object);
	if (!next)
	{
		if (!state.started)
		{
			Start(state);
		}
		return next.GetError();
	}
	state.requested = *next;
	if (!state.started)
	{
		state.live = *next;
		Start(state);
		return {};
	}
	for (const auto& name : ChangedFields(state.live, *next))
	{
		spdlog::warn("inspector: '{}' changed; the change works after a restart of the game", name);
	}
	return {};
}

[[nodiscard]] std::string ReadoutText(const InspectorState& state)
{
	if (!state.live.enabled)
	{
		return "Off in the settings";
	}
	if (!state.server || !state.server->Listening())
	{
		return std::format("Not listening: {}", state.status.Describe().value("lastError", std::string()));
	}
	return std::format("Listens on 127.0.0.1:{} ({} requests)\nDump folder: {}", state.server->Port(), state.server->Requests(),
	                   state.dumpFolder.empty() ? "not correct" : state.dumpFolder.string());
}

/// Register the settings, the fields, the readout and the status.
bool Register(InspectorState& state)
{
	auto& host = *state.host;
	bool ok = host.AddSettings("inspector", [&state](const nlohmann::json& object) { return Load(state, object); });
	const auto refused = sdk::BindFields<InspectorSettings>(
	    host, InspectorFields(), nullptr,
	    {.requested = [&state]() -> const InspectorSettings& { return state.requested; },
	     .live = [&state]() -> const InspectorSettings& { return state.live; },
	     .range =
	         [](const settings::Field<InspectorSettings>& field, const InspectorSettings& /*settings*/) {
		         return settings::FieldRange {.min = field.min, .max = field.max};
	         },
	     .edit = [&state](const settings::Field<InspectorSettings>& field, const settings::FieldValue& value,
	                      bool /*save*/) -> moa::Result<std::string> {
		     auto next = state.requested;
		     auto edit = EditInspectorField(next, field, value);
		     if (!edit)
		     {
			     return edit.GetError();
		     }
		     state.requested = next;
		     return edit->message;
	     }});
	ok = ok && refused == 0;
	ok = host.AddReadout(nullptr, "Inspector", [&state] { return ReadoutText(state); }) && ok;
	ok = host.SetStatusReader([&state] {
		auto status = state.status.Describe();
		status["listening"] = state.server && state.server->Listening();
		status["port"] = state.server ? state.server->Port() : 0;
		status["requests"] = state.server ? state.server->Requests() : 0;
		status["modQueries"] = state.remote != nullptr;
		return status;
	}) && ok;
	return ok;
}

uint32_t Init(const MoaHostApi* api, uint32_t apiVersion)
{
	if (auto checked = sdk::ModHost::Check(api, apiVersion); !checked)
	{
		if (api != nullptr && api->log != nullptr)
		{
			api->log(api->context, MOA_LOG_ERROR, checked.GetError().message.c_str());
		}
		return 0;
	}
	auto state = std::make_unique<InspectorState>();
	state->sink = sdk::UseHostLog(*api, "inspector");
	state->host = std::make_unique<sdk::ModHost>(*api, "inspector");
	auto il2cpp = Il2CppApi::Load();
	if (!il2cpp)
	{
		spdlog::error("inspector: {}", il2cpp.GetError().message);
		return 0;
	}
	state->api = std::move(*il2cpp);
	if (auto managed = Managed::Load(state->api); managed)
	{
		state->managed = *managed;
	}
	else
	{
		spdlog::warn("inspector: {}; the query objects.call is off", managed.GetError().message);
	}
	// The init thread is attached, so the dumper can find its classes now.
	state->dumper = std::make_unique<Dumper>(state->api);
	state->classes = std::make_unique<ClassList>(state->api);
	if (state->host->HasQueries())
	{
		state->remote = std::make_unique<LoaderQueries>(*state);
	}
	else
	{
		spdlog::warn("inspector: the loader has no queries of the mods; only the queries of the inspector work");
	}
	state->table = std::make_unique<QueryTable>(state->remote.get());
	AddQueries(*state);
	if (!Register(*state))
	{
		spdlog::error("inspector: the loader refused a registration; the inspector does not start");
		return 0;
	}
	s_state = state.release();
	return 1;
}

void Shutdown()
{
	if (s_state == nullptr)
	{
		return;
	}
	auto& state = *s_state;
	state.stopping = true;
	if (state.server)
	{
		state.server->Stop();
	}
	if (!state.portFile.empty())
	{
		std::error_code error;
		std::filesystem::remove(state.portFile, error);
	}
	spdlog::info("inspector: stopped");
	state.sink->Detach();
}
} // namespace

} // namespace moa_mod::inspector

extern "C" {
__declspec(dllexport) uint32_t MoaModApiVersion()
{
	return MOA_MOD_API_VERSION;
}

__declspec(dllexport) const MoaModInfo* MoaModGetInfo()
{
	static const MoaModInfo info {.id = "inspector", .name = "Inspector", .version = moa_mod::inspector::k_ModVersion};
	return &info;
}

__declspec(dllexport) uint32_t MoaModInit(const MoaHostApi* host, uint32_t apiVersion)
{
	// No C++ exception may leave the mod into the loader.
	try
	{
		return moa_mod::inspector::Init(host, apiVersion);
	}
	catch (const std::exception& error)
	{
		spdlog::error("inspector: the init stopped: {}", error.what());
	}
	catch (...)
	{
		spdlog::error("inspector: the init stopped with an unknown exception");
	}
	return 0;
}

__declspec(dllexport) void MoaModShutdown()
{
	try
	{
		moa_mod::inspector::Shutdown();
	}
	catch (...)
	{
		// The game quits. Nothing more can go to the log.
	}
}
}
