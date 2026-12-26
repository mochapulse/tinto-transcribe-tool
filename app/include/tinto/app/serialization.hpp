#pragma once

#include <string>

#include "tinto/app/types.hpp"

// JSON form of every request and result of the application layer, so a `--json` flag and an
// IPC transport (`tinto serve`) share one schema with the CLI. Field names are snake_case;
// enums are their lowercase names. Callbacks and stream pointers never serialize.
//
// Results serialize with ToJson. Requests also parse with FromJson: a missing optional
// field keeps its default, an unknown or mistyped field fails with `error` set.
namespace tinto::app {

// Version of the JSON schema; bump it when a field changes meaning.
inline constexpr int kSchemaVersion = 1;

std::string ToJson(const Outcome& value);
std::string ToJson(const JobsResult& value);
std::string ToJson(const StatusResult& value);
std::string ToJson(const RecordResult& value);
std::string ToJson(const RenameResult& value);
std::string ToJson(const StageResult& value);
std::string ToJson(const TrashResult& value);
std::string ToJson(const StopResult& value);
std::string ToJson(const AlignResult& value);
std::string ToJson(const SetupResult& value);
std::string ToJson(const CudaSetupResult& value);
std::string ToJson(const HealthResult& value);
std::string ToJson(const TrashListResult& value);
std::string ToJson(const RunsResult& value);
std::string ToJson(const DevicesResult& value);

std::string ToJson(const StatusRequest& value);
std::string ToJson(const RecordRequest& value);
std::string ToJson(const RenameRequest& value);
std::string ToJson(const DeleteRequest& value);
std::string ToJson(const RestoreRequest& value);
std::string ToJson(const StageRequest& value);
std::string ToJson(const StopRequest& value);
std::string ToJson(const AlignRequest& value);
std::string ToJson(const SetupRequest& value);
std::string ToJson(const HealthRequest& value);
std::string ToJson(const RunsRequest& value);

bool FromJson(const std::string& text, StatusRequest& out, std::string& error);
bool FromJson(const std::string& text, RecordRequest& out, std::string& error);
bool FromJson(const std::string& text, RenameRequest& out, std::string& error);
bool FromJson(const std::string& text, DeleteRequest& out, std::string& error);
bool FromJson(const std::string& text, RestoreRequest& out, std::string& error);
bool FromJson(const std::string& text, StageRequest& out, std::string& error);
bool FromJson(const std::string& text, StopRequest& out, std::string& error);
bool FromJson(const std::string& text, AlignRequest& out, std::string& error);
bool FromJson(const std::string& text, SetupRequest& out, std::string& error);
bool FromJson(const std::string& text, CudaSetupRequest& out, std::string& error);
bool FromJson(const std::string& text, HealthRequest& out, std::string& error);
bool FromJson(const std::string& text, RunsRequest& out, std::string& error);

}  // namespace tinto::app
