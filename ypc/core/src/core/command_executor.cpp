#include "ypc/core/command_executor.h"
#include <cstdio>
#include <string>
#include <sys/wait.h>

namespace ypc {

namespace internal {
int command_executor_helper::execute_command(const std::string &command,
                                             std::string &output) {
  const int max_buffer = 256;
  char buffer[max_buffer];
  std::string cmd = command;
  cmd.append(" 2>&1");

  FILE *stream = popen(cmd.c_str(), "r");
  if (stream == nullptr) {
    return -1;
  }
  while (fgets(buffer, max_buffer, stream) != nullptr) {
    output.append(buffer);
  }
  int status = pclose(stream);
  if (status == -1) {
    return -1;
  }
  if (WIFEXITED(status)) {
    return WEXITSTATUS(status);
  }
  return status;
}
} // namespace internal

int command_executor::execute_command(const std::string &cmd) {
  std::string output;
  return execute_command(cmd, output);
}

int command_executor::execute_command(const std::string &cmd,
                                      std::string &output) {
  return internal::command_executor_helper::execute_command(cmd, output);
}
} // namespace ypc
