#pragma once

#include <cstddef>
#include <iosfwd>

#include "tinto/app/app.hpp"

// `tinto serve`: the UI transport. Reads line-delimited JSON-RPC 2.0 requests from `in`, runs
// the matching app/ use case and writes one response line per request to `out`. It has no
// network port, no state beyond the job store, and returns when `in` reaches end of file
// (exit code 0) without touching running stage workers. Protocol: docs/serve-protocol.md.
namespace tinto::app {

// Stable JSON-RPC error codes of the protocol (see docs/serve-protocol.md).
inline constexpr int kErrParse = -32700;
inline constexpr int kErrInvalidRequest = -32600;
inline constexpr int kErrMethodNotFound = -32601;
inline constexpr int kErrInvalidParams = -32602;
inline constexpr int kErrInternal = -32000;
inline constexpr int kErrVersionMismatch = -32010;

// Limits on one request line (documented in docs/serve-protocol.md): a longer line or a deeper
// nesting is answered with an invalid_request error (id null) and the server keeps reading.
inline constexpr std::size_t kMaxLineBytes = 16u * 1024 * 1024;
inline constexpr std::size_t kMaxNestingDepth = 256;

int Serve(App& app, std::istream& in, std::ostream& out);

}  // namespace tinto::app
