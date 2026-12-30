#include <curl/curl.h>
#include <glog/logging.h>
#include <hpda/extractor/paged_https_extractor.h>
#include <limits>
#include <mutex>

namespace {
constexpr size_t kMaxHttpsResponseBytes = 32u * 1024u * 1024u;
std::once_flag g_curl_init_once;

size_t writeFunction(void *ptr, size_t size, size_t nmemb, void *userdata) {
  if (ptr == nullptr || userdata == nullptr) {
    return 0;
  }
  if (size != 0 && nmemb > std::numeric_limits<size_t>::max() / size) {
    return 0;
  }
  const size_t total = size * nmemb;
  auto *data = static_cast<std::string *>(userdata);
  if (total > kMaxHttpsResponseBytes ||
      data->size() > kMaxHttpsResponseBytes - total) {
    return 0;
  }
  try {
    data->append(static_cast<const char *>(ptr), total);
  } catch (...) {
    return 0;
  }
  return total;
}
} // namespace

namespace hpda {
namespace extractor {
namespace internal {

paged_https_extractor_impl::paged_https_extractor_impl(
    const std::string &domain, const std::string &path, int page_limit,
    const next_page_request_t &func,
    const start_index_picker_t &start_index_picker,
    const end_index_picker_t &end_index_picker)
    : m_index(0), m_page_limit(page_limit), m_domain(domain), m_path(path),
      m_next_page_request(func), m_start_index_picker(start_index_picker),
      m_end_index_picker(end_index_picker), m_reach_end(false) {
  std::call_once(g_curl_init_once,
                 []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

paged_https_extractor_impl::~paged_https_extractor_impl() = default;

bool paged_https_extractor_impl::process() {
  m_response.clear();
  try {
    if (m_reach_end) {
      return false;
    }

    std::string path =
        m_next_page_request(m_domain + m_path, m_index, m_page_limit);
    m_response = request(path);
    if (m_response.empty()) {
      m_reach_end = true;
      return false;
    }
    std::stringstream ss;
    ss << m_response;
    boost::property_tree::ptree tree;
    boost::property_tree::read_json(ss, tree);
    m_index = m_start_index_picker(tree);
    auto end_index = m_end_index_picker(tree);
    if (end_index - m_index < m_page_limit) {
      m_reach_end = true;
    } else {
      m_reach_end = false;
    }
    m_index = end_index;
    return true;
  } catch (const std::exception &) {
    return false;
  }
}

std::string paged_https_extractor_impl::output_value() { return m_response; }

std::string paged_https_extractor_impl::request(const std::string &url) {
  CURL *curl = curl_easy_init();
  std::string response_string;
  if (curl != nullptr) {
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeFunction);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_string);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
      LOG(ERROR) << "curl_easy_perform() failed: " << curl_easy_strerror(res);
      response_string.clear();
    }

    curl_easy_cleanup(curl);
  }
  return response_string;
}
} // namespace internal
} // namespace extractor
} // namespace hpda
