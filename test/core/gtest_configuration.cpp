#include "ypc/core/configuration.h"
#include "ypc/core/filesystem.h"
#include <boost/filesystem.hpp>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <unistd.h>

namespace {
class ConfigEnvGuard {
public:
  ConfigEnvGuard() : m_orig_cwd(boost::filesystem::current_path()) {
    const char *old_home = std::getenv("HOME");
    if (old_home != nullptr) {
      m_had_home = true;
      m_orig_home = old_home;
    }
    char tmpl[] = "/tmp/ypc_gtest_cfg_XXXXXX";
    char *dir = ::mkdtemp(tmpl);
    if (dir == nullptr) {
      throw std::runtime_error("mkdtemp failed");
    }
    m_root = dir;
    m_home = m_root / "home";
    m_work = m_root / "work";
    boost::filesystem::create_directories(m_home);
    boost::filesystem::create_directories(m_work);
    ::setenv("HOME", m_home.c_str(), 1);
    boost::filesystem::current_path(m_work);
  }
  ~ConfigEnvGuard() {
    boost::system::error_code ec;
    boost::filesystem::current_path(m_orig_cwd, ec);
    if (m_had_home) {
      ::setenv("HOME", m_orig_home.c_str(), 1);
    } else {
      ::unsetenv("HOME");
    }
    boost::filesystem::remove_all(m_root, ec);
  }
  const boost::filesystem::path &home() const { return m_home; }
  const boost::filesystem::path &work() const { return m_work; }

private:
  boost::filesystem::path m_orig_cwd;
  bool m_had_home = false;
  std::string m_orig_home;
  boost::filesystem::path m_root;
  boost::filesystem::path m_home;
  boost::filesystem::path m_work;
};

void write_text_file(const boost::filesystem::path &p,
                     const std::string &content) {
  std::ofstream ofs(p.string(), std::ios::trunc);
  ASSERT_TRUE(ofs.good());
  ofs << content;
}
} // namespace

TEST(test_configuration, create_logdir_if_not_exist) {
  ConfigEnvGuard env;
  boost::filesystem::path h(ypc::home_directory());
  h = h / boost::filesystem::path(".yeez.log/");
  EXPECT_EQ(h.generic_string(),
            ypc::configuration::instance().create_logdir_if_not_exist());
  EXPECT_TRUE(boost::filesystem::is_directory(h));
}

TEST(test_configuration, find_db_config_file) {
  ConfigEnvGuard env;
  auto &ins = ypc::configuration::instance();
  const std::string filename("ypc_gtest_unique_cfg_xx");
  EXPECT_THROW(ins.find_db_config_file(filename), std::runtime_error);

  // Found in HOME when absent from current directory
  boost::filesystem::path p_home = env.home() / filename;
  write_text_file(p_home, "");
  EXPECT_EQ(ins.find_db_config_file(filename), p_home.generic_string());

  // Current directory takes precedence over HOME
  boost::filesystem::path p_work = env.work() / filename;
  write_text_file(p_work, "");
  EXPECT_EQ(ins.find_db_config_file(filename), p_work.generic_string());
}

TEST(test_configuration, read_db_config_file) {
  ConfigEnvGuard env;
  auto &ins = ypc::configuration::instance();
  const std::string filename("gtest_mysql.conf");
  const boost::filesystem::path p = env.work() / filename;

  EXPECT_THROW(ins.read_db_config_file(filename), std::runtime_error);
  write_text_file(p, "[mysql]\n");
  EXPECT_THROW(ins.read_db_config_file(filename), std::runtime_error);
  write_text_file(p, "[mysql]\nurl = tcp://127.0.0.1:3306\n");
  EXPECT_THROW(ins.read_db_config_file(filename), std::runtime_error);
  write_text_file(p, "[mysql]\nurl = tcp://127.0.0.1:3306\nusr-name = xx\n");
  EXPECT_THROW(ins.read_db_config_file(filename), std::runtime_error);
  write_text_file(
      p, "[mysql]\nurl = tcp://127.0.0.1:3306\nusr-name = xx\nusr-password = yy\n");
  EXPECT_THROW(ins.read_db_config_file(filename), std::runtime_error);
  write_text_file(
      p,
      "[mysql]\nurl = tcp://127.0.0.1:3306\nusr-name = xx\nusr-password = yy\ndatabase = zz\n");

  auto ret = ins.read_db_config_file(filename);
  EXPECT_EQ(ret.get<db_url>(), "tcp://127.0.0.1:3306");
  EXPECT_EQ(ret.get<db_usr>(), "xx");
  EXPECT_EQ(ret.get<db_pass>(), "yy");
  EXPECT_EQ(ret.get<db_dbname>(), "zz");
}

TEST(test_configuration, read_net_info_from_file) {
  ConfigEnvGuard env;
  auto &ins = ypc::configuration::instance();
  const std::string filename("gtest_net.conf");
  const boost::filesystem::path p = env.work() / filename;

  EXPECT_THROW(ins.read_net_info_from_file(filename), std::runtime_error);
  write_text_file(p, "[net]\n");
  EXPECT_THROW(ins.read_net_info_from_file(filename), std::runtime_error);
  write_text_file(p, "[net]\ncontrol-port = 9876\n");

  auto ret = ins.read_net_info_from_file(filename);
  EXPECT_EQ(ret.get<ctrl_net_port>(), 9876);
}
