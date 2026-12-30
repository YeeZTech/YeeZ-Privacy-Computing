#include "iris_reader.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

void *create_item_reader(const char *file_path, int len) {
  if (file_path == nullptr || len <= 0) {
    return nullptr;
  }
  std::string path(file_path, static_cast<size_t>(len));
  auto *s = new std::ifstream(path);
  if (!s->is_open()) {
    delete s;
    return nullptr;
  }
  return s;
}

int reset_for_read(void *handle) {
  if (handle == nullptr) {
    return -1;
  }
  auto *is = static_cast<std::ifstream *>(handle);
  is->clear();
  is->seekg(0, std::ifstream::beg);
  return 0;
}

int read_item_data(void *handle, char *buf, int *len) {
  if (handle == nullptr || len == nullptr) {
    return -1;
  }

  std::string s;
  auto *is = static_cast<std::ifstream *>(handle);
  const std::streampos saved_pos = (buf == nullptr) ? is->tellg() : std::streampos(0);
  if (!std::getline(*is, s)) {
    return 1;
  }
  if (s.size() > static_cast<size_t>(INT32_MAX)) {
    return -1;
  }
  const int needed = static_cast<int>(s.size());
  const int capacity = *len;
  *len = needed;
  if (buf == nullptr) {
    // Restore stream position on length-query call so the line is not skipped.
    is->clear();
    is->seekg(saved_pos);
    return 0;
  }
  if (capacity < needed) {
    return -1;
  }
  if (needed > 0) {
    memcpy(buf, s.data(), s.size());
  }

  return 0;
}

int close_item_reader(void *handle) {
  if (handle == nullptr) {
    return 0;
  }
  auto *is = static_cast<std::ifstream *>(handle);
  is->close();
  delete is;
  return 0;
}

uint64_t get_item_number(void *handle) {
  if (handle == nullptr) {
    return 0;
  }
  auto *is = static_cast<std::ifstream *>(handle);
  is->clear();
  is->seekg(0, is->beg);
  uint64_t n = 0;
  std::string s = "s";
  while (s.size() > 0 && !is->eof()) {
    s.clear();
    std::getline(*is, s);
    if (s.size() > 0) {
      n++;
    }
  }
  // must clear ifstream before seekg
  is->clear();
  is->seekg(0, is->beg);
  return n;
}
