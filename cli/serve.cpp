// `tinto serve`: the UI transport, JSON-RPC 2.0 over stdin/stdout (docs/serve-protocol.md).
#include <iostream>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#endif

#include "cli.hpp"
#include "tinto/app/serve.hpp"

namespace tinto::cli {

int Serve(tinto::app::App& app, const std::vector<std::string>& args) {
  if (!args.empty()) {
    std::cerr << "serve: unexpected argument; see 'tinto help serve'\n";
    return 2;
  }
#ifdef _WIN32
  // Lines end in \n and carry UTF-8 bytes unchanged.
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  return tinto::app::Serve(app, std::cin, std::cout);
}

}  // namespace tinto::cli
