#include "cmd_line.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
void secure_wipe(void *ptr, size_t len) {
  if (ptr == nullptr || len == 0) {
    return;
  }
  auto *p = static_cast<volatile uint8_t *>(ptr);
  for (size_t i = 0; i < len; ++i) {
    p[i] = 0;
  }
}

bool write_secret_file_0600(const std::string &path, const std::string &data) {
  const int fd =
      ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
  if (fd < 0) {
    std::cerr << "failed to open key file " << path << ": "
              << std::strerror(errno) << std::endl;
    return false;
  }
  if (::fchmod(fd, 0600) != 0) {
    std::cerr << "failed to set 0600 permissions on " << path << ": "
              << std::strerror(errno) << std::endl;
    ::close(fd);
    return false;
  }
  size_t written = 0;
  while (written < data.size()) {
    const ssize_t n =
        ::write(fd, data.data() + written, data.size() - written);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      std::cerr << "failed to write key file " << path << ": "
                << std::strerror(errno) << std::endl;
      ::close(fd);
      return false;
    }
    written += static_cast<size_t>(n);
  }
  if (::close(fd) != 0) {
    std::cerr << "failed to close key file " << path << ": "
              << std::strerror(errno) << std::endl;
    return false;
  }
  return true;
}
} // namespace

int getch() {
  int ch;
  struct termios t_old{}, t_new{};

  tcgetattr(STDIN_FILENO, &t_old);
  t_new = t_old;
  t_new.c_lflag &= ~(ICANON | ECHO);
  tcsetattr(STDIN_FILENO, TCSANOW, &t_new);

  ch = getchar();

  tcsetattr(STDIN_FILENO, TCSANOW, &t_old);
  return ch;
}

std::string getpass(const char *prompt, bool show_asterisk = true) {
  const char BACKSPACE = 127;
  const char RETURN = 10;

  std::string password;
  unsigned char ch = 0;

  std::cout << prompt << std::endl;

  while ((ch = getch()) != RETURN) {
    if (ch == BACKSPACE) {
      if (password.length() != 0) {
        if (show_asterisk) {
          std::cout << "\b \b";
        }
        password.resize(password.length() - 1);
      }
    } else {
      password += ch;
      if (show_asterisk) {
        std::cout << '*';
      }
    }
  }
  std::cout << std::endl;
  return password;
}

int gen_key(ypc::terminus::crypto_pack *crypto,
            const boost::program_options::variables_map &vm) {
  if (vm.count("no-password") == 0u) {
    // TODO we should encrypt the private key with password
    std::cerr << "We do not support password mode yet." << std::endl;
    return -1;
  }

  auto private_key = crypto->gen_ecc_private_key();
  if (private_key.empty()) {
    std::cerr << "failed to generate private key" << std::endl;
    return -1;
  }
  auto public_key = crypto->gen_ecc_public_key_from_private_key(private_key);
  if (public_key.empty()) {
    secure_wipe(private_key.data(), private_key.size());
    std::cerr << "failed to generate public key " << std::endl;
    return -1;
  }
  ypc_key_t k;
  k.set<ntt::pkey, ntt::private_key>(public_key, private_key);

  std::string json_str = ypc::ntjson::to_json(k);
  secure_wipe(private_key.data(), private_key.size());
  k.set<ntt::private_key>(ypc::bytes());

  int rc = 0;
  if (vm.count("output") == 0u) {
    std::cout << json_str << std::endl;
  } else {
    std::string output_path =
        ypc::complete_path(vm["output"].as<std::string>());
    if (!write_secret_file_0600(output_path, json_str)) {
      rc = -1;
    }
  }
  if (!json_str.empty()) {
    secure_wipe(&json_str[0], json_str.size());
  }
  return rc;
}
