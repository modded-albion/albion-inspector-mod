/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <charconv>

#include <format>
#include <utility>

#include <moa_mod/inspector/Protocol.h>

namespace moa_mod::inspector
{

bool LineReader::Append(std::string_view bytes)
{
	_buffer.append(bytes);
	const auto end = _buffer.rfind('\n');
	const auto open = end == std::string::npos ? _buffer.size() : _buffer.size() - end - 1;
	return open <= _limit;
}

std::optional<std::string> LineReader::Next()
{
	const auto end = _buffer.find('\n');
	if (end == std::string::npos)
	{
		return std::nullopt;
	}
	auto line = _buffer.substr(0, end);
	_buffer.erase(0, end + 1);
	if (!line.empty() && line.back() == '\r')
	{
		line.pop_back();
	}
	return line;
}

moa::Result<Request> ParseRequest(std::string_view line)
{
	auto object = nlohmann::json::parse(line, nullptr, false);
	if (object.is_discarded())
	{
		return moa::MakeError("the request is not JSON");
	}
	if (!object.is_object())
	{
		return moa::MakeError("the request is not a JSON object");
	}
	Request request;
	request.id = object.value("id", nlohmann::json());
	const auto query = object.find("query");
	if (query == object.end() || !query->is_string())
	{
		return moa::MakeError("the request has no query name");
	}
	request.query = query->get<std::string>();
	if (const auto params = object.find("params"); params != object.end() && !params->is_null())
	{
		if (!params->is_object())
		{
			return moa::MakeError("the parameters of the query '{}' are not a JSON object", request.query);
		}
		request.params = *params;
	}
	return request;
}

nlohmann::json Success(const nlohmann::json& id, nlohmann::json result)
{
	return {{"id", id}, {"ok", true}, {"result", std::move(result)}};
}

nlohmann::json Failure(const nlohmann::json& id, std::string_view error)
{
	return {{"id", id}, {"ok", false}, {"error", std::string(error)}};
}

std::string FormatAnswer(const nlohmann::json& answer)
{
	return answer.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
}

moa::Result<uint16_t> ResolvePort(const std::optional<std::string>& environment, int settingsPort)
{
	int port = settingsPort;
	if (environment && !environment->empty())
	{
		const auto* first = environment->data();
		const auto* last = first + environment->size();
		const auto [end, error] = std::from_chars(first, last, port);
		if (error != std::errc() || end != last)
		{
			return moa::MakeError("MOA_INSPECT_PORT is not a number: '{}'", *environment);
		}
	}
	if (port < 1 || port > 65535)
	{
		return moa::MakeError("the port {} is not between 1 and 65535", port);
	}
	return static_cast<uint16_t>(port);
}

std::string PortFileName(uint32_t processId)
{
	return std::format("{}.json", processId);
}

nlohmann::json PortFileJson(uint32_t processId, uint16_t port, std::string_view buildGuid, std::string_view gameFolder)
{
	return {{"pid", processId},
	        {"port", port},
	        {"buildGuid", std::string(buildGuid)},
	        {"game", std::string(gameFolder)},
	        {"server", "inspector.dll"}};
}

} // namespace moa_mod::inspector
