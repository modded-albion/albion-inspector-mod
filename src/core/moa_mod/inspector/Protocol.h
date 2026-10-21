/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>
#include <string>
#include <string_view>

#include <moa/common/Result.h>
#include <nlohmann/json.hpp>

namespace moa_mod::inspector
{

/// The port of the inspector when the settings and MOA_INSPECT_PORT do not give one. The research mod uses the same
/// port, so the tools of the research mod find this inspector.
inline constexpr uint16_t k_DefaultPort = 47900;

/// The longest text of a connection that has no line end. A longer request closes the connection.
inline constexpr size_t k_MaxRequestSize = 1024 * 1024;

/// Divides the bytes of a connection into lines. Each line is one request.
class LineReader
{
public:
	explicit LineReader(size_t limit = k_MaxRequestSize)
	    : _limit(limit)
	{
	}

	/// Add the bytes that the connection received. Return false if the text with no line end is longer than the limit.
	[[nodiscard]] bool Append(std::string_view bytes);

	/// Remove the next complete line from the buffer and return it, with no line end. Return nothing if no line is
	/// complete.
	[[nodiscard]] std::optional<std::string> Next();

private:
	std::string _buffer;
	size_t _limit;
};

/// One request: {"id": any, "query": "name", "params": {...}}.
struct Request
{
	nlohmann::json id;
	std::string query;
	nlohmann::json params = nlohmann::json::object();
};

/// Read one line as a request. A missing "params" or a null "params" gives an empty object.
[[nodiscard]] moa::Result<Request> ParseRequest(std::string_view line);

/// The answer of a query that completed: {"id", "ok": true, "result"}.
[[nodiscard]] nlohmann::json Success(const nlohmann::json& id, nlohmann::json result);

/// The answer of a query that failed: {"id", "ok": false, "error"}.
[[nodiscard]] nlohmann::json Failure(const nlohmann::json& id, std::string_view error);

/// The text of an answer: one line of JSON with a line end. A text that is not UTF-8 gets replacement characters.
[[nodiscard]] std::string FormatAnswer(const nlohmann::json& answer);

/// The port that the inspector uses: MOA_INSPECT_PORT (`environment`) if it is set, else the port of the settings.
[[nodiscard]] moa::Result<uint16_t> ResolvePort(const std::optional<std::string>& environment, int settingsPort);

/// The file that tells the tools the port of the inspector of one game: `<temp>/moa-inspector/<pid>.json`. The tools
/// of the research mod read the same file.
[[nodiscard]] std::string PortFileName(uint32_t processId);

/// The content of the port file.
[[nodiscard]] nlohmann::json PortFileJson(uint32_t processId, uint16_t port, std::string_view buildGuid,
                                          std::string_view gameFolder);

} // namespace moa_mod::inspector
